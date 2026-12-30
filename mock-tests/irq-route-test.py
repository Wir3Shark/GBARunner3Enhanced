"""Model the actual preprocessed zero-copy IRQ route, not ARM execution/timing."""
import itertools
import pathlib
import re
import subprocess
import sys

source = pathlib.Path(sys.argv[1])
asm = subprocess.check_output([
    "gcc", "-E", "-P", "-x", "assembler-with-cpp",
    "-I" + str(source / "code/core/common"),
    str(source / "code/core/arm9/source/Emulator/VBlankIrq.s"),
], text=True)
labels, instructions = {}, []
for line in asm.splitlines():
    line = line.strip()
    if line.endswith(":"):
        labels[line[:-1]] = len(instructions)
    elif line and not line.startswith("."):
        instructions.append(line)

def simulate(state, busy, line, motion, menu, fifo, work, input_changed, status_changed, frame=False):
    mem = {
        "emu_zeroCopyBgMode": 0x16C25 if frame else 0x16824,
        0x04001000: 0x10000,
        0x04000066: 0x8000 if busy else 0,
        0x04000006: line,
        "emu_zeroCopyFitState": state,
        "emu_zeroCopyMotionEnabled": motion,
        "emu_bottomMenuEnabled": menu,
        "emu_captureSkipped": 7,
        "emu_bottomMenuFifoActive": fifo,
        "emu_bottomMenuWorkFlags": work,
        "gba_bottomMenuShared+32": 1 if input_changed else 0,
        "gba_bottomMenuShared+36": 1 if status_changed else 0,
        "emu_bottomMenuLastInput": 0,
        "emu_bottomMenuLastStatus": 0,
    }
    regs, stack, calls, writes = {}, [], [], []
    pc = labels["updateZeroCopyFit"]
    flags = {"eq": False, "ne": True, "lo": False, "hi": False}
    def value(s):
        s = s.strip()
        if s.startswith("#"):
            return int(s[1:], 0)
        if s.startswith("="):
            try:
                return int(s[1:].strip(), 0)
            except ValueError:
                return s[1:].strip()
        if s in regs:
            return regs[s]
        return s
    def address(s):
        if s.startswith("["):
            parts = [x.strip() for x in s[1:-1].split(",")]
            return value(parts[0]) + value(parts[1]) if len(parts) > 1 else value(parts[0])
        return s
    for _ in range(100):
        if pc == labels["emu_vblankDmaJumpInstruction"]:
            assert not stack
            return calls, writes, mem
        assert pc != labels["updateScaledDisplayCapture"], "legacy copy entered"
        op, args = instructions[pc].split(None, 1)
        pc += 1
        cond = op[-2:]
        if cond in flags:
            if not flags[cond]:
                continue
            op = op[:-2]
        if op == "mcr":
            continue  # model cache maintenance as coherent reads
        if op in ("push", "pop"):
            if op == "push":
                stack.append(dict(regs))
            else:
                regs = stack.pop()
            continue
        if op == "b":
            pc = labels[args]
            continue
        if op == "bl":
            calls.append((args, regs.get("r0") if args == "gba_zeroCopyMotionOnCapture" else None))
            continue
        dest, rest = (p.strip() for p in args.split(",", 1))
        if op in ("ldr", "ldrh"):
            v = value(rest) if rest.startswith("=") else mem[address(rest)]
            if dest == "pc":
                pc = labels[v]
            else:
                regs[dest] = v
        elif op == "mov":
            regs[dest] = value(rest)
        elif op == "add":
            left, right = rest.split(",", 1)
            regs[dest] = value(left) + value(right)
        elif op == "orr":
            left,right=rest.split(",",1)
            regs[dest]=value(left)|value(right)
        elif op in ("cmp", "tst"):
            a, b = value(dest), value(rest)
            eq = a == b if op == "cmp" else (a & b) == 0
            flags = {"eq": eq, "ne": not eq, "lo": a < b, "hi": a > b}
        elif op in ("str", "strh", "strb"):
            addr = address(rest)
            mem[addr] = value(dest)
            writes.append((addr, value(dest)))
        else:
            raise AssertionError((op, args))
    raise AssertionError("IRQ route did not reach guest DMA/save continuation")

count = 0
for state, busy, line, motion, menu, fifo, work, input_changed, status_changed, frame in itertools.product(
        (1, 2, 3), (0, 1), (191, 192, 219, 220, 221, 244, 245, 250, 251),
        (0, 1), (0, 1), (0, 1), (0, 1, 2, 3), (0, 1), (0, 1), (False, True)):
    if (not menu and (fifo or work)) or (fifo and not work & 2):
        continue
    calls, writes, mem = simulate(state, busy, line, motion, menu, fifo, work, input_changed, status_changed, frame)
    present = not busy and 192 <= line <= 244
    expected = []
    if present:
        if state == 2:
            assert writes[:2] == [(0x04000242, 0x8084), (0x04001000, 0x16C25 if frame else 0x16824)]
            next_state, arm = 3, 0x8033
        else:
            if state == 3:
                assert writes[:2] == [(0x04000242, 0x8480), (0x04001000, 0x17024)]
            next_state, arm = 2, 0x8032
        assert len(writes) == (2 if state == 1 else 4)
        assert mem["emu_captureSkipped"] == 7
        assert writes[-2:] == [(0x04000066, arm), ("emu_zeroCopyFitState", next_state)]
        if motion and line <= 220:
            expected.append(("gba_zeroCopyMotionOnCapture", next_state))
    else:
        assert writes == ([("emu_captureSkipped",8)] if menu else [])
        assert mem["emu_zeroCopyFitState"] == state
        assert mem["emu_captureSkipped"] == (8 if menu else 7)
    # The called arm helper checks its own 192..250 VCOUNT window; no DMA
    # is modeled here. The actual menu poll has a separate 192..244 gate.
    if menu and fifo:
        expected.append(("gba_bottomMenuArmVBlank", None))
    if menu and 192 <= line <= 244 and (work & 1 or input_changed or (work & 2 and status_changed)):
        expected.append(("gba_bottomMenuVBlank", None))
    assert calls == expected, (state, busy, line, motion, menu, fifo, work, input_changed, status_changed, calls, expected)
    count += 1
print(f"PASS: {count} preprocessed zero-copy IRQ route cases; bank swaps, busy/late skips, motion deadline, FIFO rearm, idle/input/status/work gates and guest continuation (instruction model, not target assembly)")
