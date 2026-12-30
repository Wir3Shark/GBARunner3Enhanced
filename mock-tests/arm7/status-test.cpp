#include "common.h"
#include "SystemIpcService.h"
#include "BottomMenuShared.h"
#include "BottomMenuStatus.h"
#include "libtwl/sio/sioRtc.h"
#include "nds/arm7/touch.h"
#include <sys/mman.h>
#include <cassert>
#include <iostream>
unsigned reads,rtcReads,lightChanges,penReads,xyReads,diagnosticReads;
extern "C" void sndt_getTimingStats(unsigned* peak,unsigned* late) {
    ++diagnosticReads; *peak=76; *late=3;
}
extern "C" unsigned gbas_getPcmGapTicks() { return 123; }
bool twlTouch,penDown;
u8 rawBattery=0x0F;
bool isDSiMode(){return true;}
void pmic_setTopBacklightEnable(bool){}
void pmic_setBottomBacklightEnable(bool){++lightChanges;}
u8 mcu_readReg(u8 reg){assert(reg==0x20);++reads;return rawBattery;}
u32 rtc_readStatus1(){return RTC_STATUS1_24HOUR;}
void rtc_readTime(rtc_time_t* t){++rtcReads;*t={0x23,0,0x59,0x59};}
bool cdcIsAvailable(){return twlTouch;}
void touchInit(){}
bool touchPenDown(){++penReads;return penDown;}
void touchReadXY(touchPosition* pos){++xyReads;*pos={1,1,30,40};}
void frames(unsigned n){while(n--)SystemIpcService::TickMenuStatus();}
int main(){
    assert(mmap((void*)0x02040000,4096,PROT_READ|PROT_WRITE,MAP_FIXED|MAP_ANONYMOUS|MAP_PRIVATE,-1,0)!=(void*)-1);
    assert(mmap((void*)0x04000000,4096,PROT_READ|PROT_WRITE,MAP_FIXED|MAP_ANONYMOUS|MAP_PRIVATE,-1,0)!=(void*)-1);
    auto* shared=(BottomMenuShared*)0x02040000;
    auto* ext=(volatile u16*)0x04000136;
    *ext=0x43;
    shared->options=MENU_STATUS_EXTRAS;
    SystemIpcService service;
    const unsigned cmd=((0x02040000-0x02000000)>>5)<<4 | SYSTEM_IPC_CMD_REGISTER_BOTTOM_MENU;
    service.HandleMessage(cmd);
    assert(reads==1 && rtcReads==1 && menuClockCode(shared->status)==1440 && menuBatteryCode(shared->status)==5);
    frames(60);
    service.UpdateBottomMenu();
    assert(reads==1); // hidden: no I2C
    shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_STATUS_REFRESH|MENU_REQUEST_TOUCH;
    service.UpdateBottomMenu();
    assert(menuClockCode(shared->status)==1 && reads==1);
    frames(MENU_BATTERY_REFRESH_FRAMES);
    rawBattery=0x07;
    *ext=0x03; // pen down: don't read battery
    service.UpdateBottomMenu();assert(reads==1);
    *ext=0x43;
    service.UpdateBottomMenu();assert(reads==2 && menuBatteryCode(shared->status)==3);
    service.UpdateBottomMenu();assert(reads==2);
    // FIFO open is display-only: don't poll battery there.
    frames(MENU_BATTERY_REFRESH_FRAMES);
    shared->request=MENU_REQUEST_LIGHT;
    service.UpdateBottomMenu();assert(reads==2);
    shared->request=0;
    service.UpdateBottomMenu();assert(reads==2);
    // Disabled extras make zero RTC/MCU requests, including registration.
    shared->options=0;
    service.HandleMessage(cmd);
    frames(MENU_BATTERY_REFRESH_FRAMES);
    shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_STATUS_REFRESH;
    service.UpdateBottomMenu();service.UpdateBottomMenu();
    assert(reads==2 && rtcReads==1 && shared->status==0);
    assert(menuRtcClockCode(0x12,0x05,false,false)==6);
    assert(menuRtcClockCode(0x12,0x05,false,true)==726);
    assert(menuRtcClockCode(0x13,0x05,false,true)==0);
    assert(menuRtcClockCode(0x1A,0x05,true,false)==0);
    constexpr unsigned codes[16]={0,1,1,2,1,2,2,3,2,3,3,4,3,4,4,5};
    for(unsigned raw=0;raw<16;++raw) {
        assert(menuDecodeBattery(raw)==codes[raw]);
        assert(menuDecodeBattery(raw|0x80)==6);
    }
    assert(menuDecodeBattery(0xFF)==0 && menuDecodeBattery(0x80)==6);
    assert(sizeof(BottomMenuShared)==64);
    // Test hidden DSi codec path. Default must not touch the codec.
    twlTouch=true;
    shared->request=0;
    const unsigned originalPen=penReads, originalXY=xyReads;
    for(int i=0;i<32;++i) service.UpdateBottomMenu();
    assert(penReads==originalPen && xyReads==originalXY);
    // With opt-in, one pen check per 8 VBlanks, no coordinates while dark.
    shared->options=MENU_OPTION_TOUCH_WAKE;
    service.HandleMessage(cmd);
    penDown=true;
    for(int i=0;i<32;++i) service.UpdateBottomMenu();
    assert(penReads==originalPen+4 && xyReads==originalXY);
    assert((shared->input & (MENU_INPUT_PEN|MENU_INPUT_COORDS))==MENU_INPUT_PEN);
    shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_TOUCH;
    for(int i=0;i<12;++i) service.UpdateBottomMenu();
    assert(xyReads==originalXY); // wait for the wake press to release
    penDown=false;
    for(int i=0;i<4;++i) service.UpdateBottomMenu();
    assert(!(shared->input & MENU_INPUT_PEN));
    penDown=true;
    for(int i=0;i<4;++i) service.UpdateBottomMenu();
    assert(xyReads==originalXY+1 && (shared->input & MENU_INPUT_COORDS));
    shared->request=0;
    for(int i=0;i<16;++i) {
        service.UpdateBottomMenu();
        assert((shared->input & (MENU_INPUT_PEN|MENU_INPUT_COORDS))==MENU_INPUT_PEN);
    }
    assert(xyReads==originalXY+1);
    penDown=false;
    for(int i=0;i<8;++i) service.UpdateBottomMenu();
    assert(!(shared->input & MENU_INPUT_PEN));
    shared->request=MENU_REQUEST_EXIT;
    const unsigned beforeExit=penReads;
    for(int i=0;i<16;++i) service.UpdateBottomMenu();
    assert(penReads==beforeExit);
    // NTR pen detection is register-only while hidden.
    twlTouch=false; shared->request=0; *ext=0x03;
    service.UpdateBottomMenu();
    assert((shared->input & (MENU_INPUT_PEN|MENU_INPUT_COORDS))==MENU_INPUT_PEN);
    assert(penReads==beforeExit && xyReads==originalXY+1);
    *ext=0x43; service.UpdateBottomMenu(); assert(!(shared->input & MENU_INPUT_PEN));
    std::cout<<"PASS: opt-in touch wake, 8-frame codec pen throttle, no hidden XY, held wake and Resume release, disabled/exit no polling, NTR direct pen state\n";
    // A failed status refresh retains valid state; later success updates it.
    shared->options=MENU_STATUS_EXTRAS;
    shared->request=0;
    rawBattery=0x0F; service.HandleMessage(cmd); service.UpdateBottomMenu();
    assert(menuBatteryCode(shared->status)==5);
    frames(MENU_BATTERY_REFRESH_FRAMES);
    rawBattery=0; shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_STATUS_REFRESH;
    service.UpdateBottomMenu(); service.UpdateBottomMenu();
    assert(menuBatteryCode(shared->status)==5);
    frames(MENU_BATTERY_REFRESH_FRAMES); rawBattery=0x8D; service.UpdateBottomMenu();
    assert(menuBatteryCode(shared->status)==6);
    shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_DIAGNOSTICS;
    service.UpdateBottomMenu(); service.UpdateBottomMenu();
    assert(diagnosticReads==1 && shared->audioPeak==76 && shared->audioLate==3 && shared->pcmGapTicks==123);
    const auto sequence=shared->diagnosticsSequence;
    shared->request=MENU_REQUEST_LIGHT;
    service.UpdateBottomMenu();
    shared->request=MENU_REQUEST_LIGHT|MENU_REQUEST_DIAGNOSTICS;
    service.UpdateBottomMenu();
    assert(diagnosticReads==2 && shared->diagnosticsSequence==sequence+1);
    std::cout<<"PASS: one ARM7 audio snapshot per Debug visit\n";
    std::cout<<"PASS: actual ARM7 status service integration, midnight rollover, no hidden/FIFO/pen battery reads, one-minute throttle, disabled extras, valid RTC/battery codes\n";
}
