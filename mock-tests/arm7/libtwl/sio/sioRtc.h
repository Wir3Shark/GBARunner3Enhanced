#pragma once
#include "common.h"
#define RTC_STATUS1_POC 128
#define RTC_STATUS1_BLD 64
#define RTC_STATUS1_24HOUR 2
struct rtc_time_t{u8 hour:6;u8 amPm:2;u8 minute;u8 second;};
u32 rtc_readStatus1();
void rtc_readTime(rtc_time_t*);
