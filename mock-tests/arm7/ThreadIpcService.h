#pragma once
#include "common.h"
class ThreadIpcService {
public:
    ThreadIpcService(unsigned,unsigned,void*,unsigned){}
    virtual void HandleMessage(u32)=0;
    void SendResponseMessage(unsigned){}
};
