#pragma once

// 240 -> 256 is a 15:16 sampling grid. Each phase places the duplicated
// source column at phase mod 15, while sampling all 240 original columns.
constexpr unsigned gba_phaseReferenceX(unsigned phase) { return phase * 16; }

// For 160 -> 170, the exact 16:17 pattern is representable over all
// 170 rows with step 241 (8.8) and reference 15 * phase, phase 0..15.
constexpr unsigned gba_phaseReferenceY(unsigned phase) { return phase * 15; }

// Stretch uses an approximate, centered 5:6 affine transform.
// With step 213 it is exact for rows 30..161 for every phase;
// only ten outer display rows differ by one source row.
constexpr unsigned gba_stretchPhaseReferenceCentered(unsigned phase) { return 52 + 43 * phase; }

// A local rectangle protects the centered character while the world
// remains locked to the camera phase. Protected-axis boundaries are
// aligned to complete sampling periods.
constexpr int GBA_FOCUS_X0 = 112; // 7*16 -> source column 105
constexpr int GBA_FOCUS_X1 = 144; // 9*16 -> source column 135
constexpr int GBA_FOCUS_FIT_Y0 = 79; // 11 + 4*17 -> source row 64
constexpr int GBA_FOCUS_FIT_Y1 = 113; // 11 + 6*17 -> source row 96
constexpr int GBA_FOCUS_STRETCH_Y0 = 72;
constexpr int GBA_FOCUS_STRETCH_Y1 = 120;
constexpr unsigned GBA_FOCUS_FIT_PHASE = 8;
constexpr unsigned GBA_FOCUS_STRETCH_PHASE = 7;

enum class GbaPhaseLockMode : unsigned char { Off, Focus, Seamless, Smooth };

constexpr GbaPhaseLockMode gba_nextPhaseLockMode(GbaPhaseLockMode mode)
{
    switch (mode)
    {
        case GbaPhaseLockMode::Off: return GbaPhaseLockMode::Focus;
        case GbaPhaseLockMode::Focus: return GbaPhaseLockMode::Seamless;
        case GbaPhaseLockMode::Seamless: return GbaPhaseLockMode::Smooth;
        default: return GbaPhaseLockMode::Off;
    }
}

struct GbaPhaseSample
{
    unsigned scroll = 0;
    unsigned mask = 0; // 255/511 for text BGs; zero means no valid anchor
};

template<unsigned Period, unsigned ReferenceStep>
class GbaAxisPhaseLockState
{
    GbaPhaseSample _pending{};
    GbaPhaseSample _previous{};
    unsigned _phase = 0;
public:
    [[gnu::always_inline]] void Reset() { _pending = {}; _previous = {}; _phase = 0; }
    [[gnu::always_inline]] unsigned Reference() const { return ReferenceStep * _phase; }

    // Physical VBlank occurs before the guest VBlank IRQ. The current
    // shadow usually describes the just-completed capture, not the frame
    // that the guest will prepare during its upcoming IRQ.
    // Keep the old arm-time sampling selectable for comparison.
    [[gnu::always_inline]] bool OnCapture(bool copied, GbaPhaseSample next, bool completed = false)
    {
        const auto sample = completed ? next : _pending;
        const unsigned oldPhase = _phase;
        if (copied)
        {
            if (!sample.mask)
                _phase = 0;
            else if (_previous.mask != sample.mask)
                _phase = (Period - (sample.scroll % Period)) % Period;
            else
            {
                const unsigned half = (sample.mask + 1) / 2;
                const int delta = static_cast<int>(
                    (sample.scroll - _previous.scroll + half) & sample.mask)
                    - static_cast<int>(half);
                int phase = (static_cast<int>(_phase) - delta) % static_cast<int>(Period);
                if (phase < 0) phase += static_cast<int>(Period);
                _phase = static_cast<unsigned>(phase);
            }
            _previous = sample;
        }
        _pending = next;
        return copied && oldPhase != _phase;
    }
};

using GbaPhaseLockState = GbaAxisPhaseLockState<15,16>;
using GbaVerticalPhaseLockState = GbaAxisPhaseLockState<16,15>;

using GbaStretchPhaseLockState = GbaAxisPhaseLockState<5,1>;
