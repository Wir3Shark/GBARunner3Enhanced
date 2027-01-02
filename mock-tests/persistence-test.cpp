#include "persistence-io.h"
#include <cassert>
#include <cstring>
#include <iostream>
const void* mockPixels;
unsigned mockPixelFlushes, mockVramFlushes, mockVramInvalidations;
int main(){
    constexpr MenuPreferences defaults{1,1,16,0,0}, changed{2,0,10,5,1}, second{3,2,11,12,0};
    assert(globalMenuLoad(defaults)==defaults && mockSize==1024 && mockWrites==2);
    unsigned n=mockWrites;
    globalMenuStage(defaults);globalMenuPoll();assert(mockWrites==n && !globalMenuSavePending());
    globalMenuStage(changed);
    vm_nestedIrqLevel=1;globalMenuPoll();assert(mockWrites==n && globalMenuSavePending());
    vm_nestedIrqLevel=0;globalMenuTestSavedCpsr=0x11;globalMenuPoll();assert(mockWrites==n);
    globalMenuTestSavedCpsr=0x10;REG_IPCSYNC=1;globalMenuPoll();assert(mockWrites==n);
    REG_IPCSYNC=0;gGbaSaveShared.saveState=GBA_SAVE_STATE_WRITE;globalMenuPoll();assert(mockWrites==n);
    gGbaSaveShared.saveState=GBA_SAVE_STATE_CLEAN;globalMenuPoll();
    assert(mockWrites==++n && !globalMenuSavePending() && !globalMenuSaveError());
    for(int i=0;i<120;++i)globalMenuPoll();
    assert(mockWrites==n);
    assert(globalMenuLoad(defaults)==changed);
    globalMenuStage(second);globalMenuPoll();assert(mockWrites==++n && globalMenuLoad(defaults)==second);
    // Corrupted newest slot restores the previous valid record.
    mockFile[512+10]^=0xff;
    assert(globalMenuLoad(defaults)==changed);
    // A failed verification cannot replace the last good slot.
    mockCorruptWrite=true;globalMenuStage(second);globalMenuPoll();assert(globalMenuSaveError());
    mockCorruptWrite=false;assert(globalMenuLoad(defaults)==changed);
    mockFailWrite=true;globalMenuStage(second);globalMenuPoll();assert(globalMenuSaveError());
    mockFailWrite=false;assert(globalMenuLoad(defaults)==changed);
    globalMenuStage(second);vm_nestedIrqLevel=1;
    for(int i=0;i<300;++i)globalMenuPoll();
    assert(!globalMenuSavePending() && globalMenuSaveError());
    vm_nestedIrqLevel=0;assert(globalMenuLoad(defaults)==changed);
    mockFailOpen=true;assert(globalMenuLoad(defaults)==defaults && globalMenuSaveError());
    globalMenuStage(second);assert(!globalMenuSavePending());mockFailOpen=false;
    assert((!MenuPreferences{0,1,16,0,0}.IsValid()));
    static_assert(MenuPreferences{1,3,16,0,0}.IsValid());
    static_assert(!MenuPreferences{1,4,16,0,0}.IsValid());
    assert(MenuSettingsRecord::IsNewer(0,0xffffffffu));
    assert(!MenuSettingsRecord::IsNewer(0xffffffffu,0));
    // Upgrade a v0.12.3 record without changing its first 32 bytes.
    MenuSettingsRecord legacy{};
    legacy.magic=MenuSettingsRecord::Magic;
    legacy.generation=100;
    legacy.preferences=changed;
    legacy.checksum=legacy.Checksum();
    std::memset(mockFile,0,sizeof(mockFile));
    std::memcpy(mockFile,&legacy,sizeof(legacy));
    assert(globalMenuLoad(defaults)==changed && globalMenuGetAdvanced().mask==0);
    AdvancedPreferences advanced{(1u<<AdvTouchWake)|(1u<<AdvJit),1u<<AdvTouchWake};
    globalMenuStage(changed,advanced);globalMenuPoll();
    assert(globalMenuLoad(defaults)==changed && globalMenuGetAdvanced()==advanced);
    // Corrupt extension only; the legacy main checksum is still OK.
    mockFile[512+40]^=1;
    assert(globalMenuLoad(defaults)==changed && globalMenuGetAdvanced().mask==0);
    globalMenuStage(changed,advanced);globalMenuPoll();
    assert(globalMenuLoad(defaults)==changed && globalMenuGetAdvanced()==advanced);
    globalMenuStage(changed,{});globalMenuPoll();
    assert(globalMenuLoad(defaults)==changed && globalMenuGetAdvanced().mask==0);
    assert(globalMenuGetLayout()==LayoutPreferences{});
    LayoutPreferences layout{LayoutAlign|LayoutFrame|LayoutCoherent,1,2,1};
    globalMenuStage(changed,{},layout);globalMenuPoll();
    assert(globalMenuLoad(defaults)==changed && globalMenuGetLayout()==layout);
    MenuSettingsRecord slot0{},slot1{};
    std::memcpy(&slot0,mockFile,512);std::memcpy(&slot1,mockFile+512,512);
    unsigned newest=MenuSettingsRecord::IsNewer(slot1.generation,slot0.generation)?512:0;
    mockFile[newest+offsetof(MenuSettingsRecord,layout)+4]^=1;
    assert(globalMenuLoad(defaults)==changed && globalMenuGetLayout()==LayoutPreferences{});
    constexpr MenuPreferences smooth{1,3,16,0,0};
    globalMenuStage(smooth,{},layout);
    globalMenuPoll();
    assert(globalMenuLoad(defaults)==smooth && globalMenuGetLayout()==layout);
    constexpr MenuPreferences agbVivid{1,1,16,13,0};
    static_assert(agbVivid.IsValid());
    static_assert(!MenuPreferences{1,1,16,14,0}.IsValid());
    globalMenuStage(agbVivid,{},layout);
    globalMenuPoll();
    assert(globalMenuLoad(defaults)==agbVivid && globalMenuGetLayout()==layout);
    assert(globalMenuGetSmoothStrength()==0);
    globalMenuStage(agbVivid,{},layout,3);globalMenuPoll();
    assert(globalMenuLoad(defaults)==agbVivid && globalMenuGetSmoothStrength()==3);
    globalMenuStage(agbVivid,{},layout,4);globalMenuPoll();assert(globalMenuGetSmoothStrength()==3);
    // A corrupted strength extension must fall back to the prior complete slot.
    std::memcpy(&slot0,mockFile,512);std::memcpy(&slot1,mockFile+512,512);
    newest=MenuSettingsRecord::IsNewer(slot1.generation,slot0.generation)?512:0;
    mockFile[newest+offsetof(MenuSettingsRecord,smoothStrength)]^=1;
    assert(globalMenuLoad(defaults)==agbVivid && globalMenuGetSmoothStrength()==0);
    globalMenuStage(agbVivid,{},layout,1);globalMenuPoll();
    assert(globalMenuLoad(defaults)==agbVivid && globalMenuGetSmoothStrength()==1);
    globalMenuStage(agbVivid,{},layout,0);globalMenuPoll();
    assert(globalMenuLoad(defaults)==agbVivid && globalMenuGetSmoothStrength()==0);
    std::cout<<"PASS: Smooth strength persistence, legacy inheritance, range and corruption recovery\n";
    std::cout<<"PASS: AGB Vivid profile persists, out-of-range color rejected\n";
    std::cout<<"PASS: Smooth mode persists in existing 512-byte record; invalid mode rejected\n";
    std::cout<<"PASS: global defaults, two-slot persistence, reload, unchanged settings, nested IRQ/FS/game save guards, corrupt record and failed write recovery, bounded wait\n";
}
