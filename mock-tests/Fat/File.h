#pragma once
#include <cstdio>
#include "Fat/ff.h"
constexpr unsigned FA_OPEN_EXISTING=0;
extern const char* mockFramePath;
class File {
    std::FILE* f=nullptr;
public:
    ~File(){if(f)std::fclose(f);}
    FRESULT Open(const char*,unsigned){if(mockFramePath)f=std::fopen(mockFramePath,"rb");return f?FR_OK:FR_DISK_ERR;}
    bool ReadExact(void* p,unsigned n){return std::fread(p,1,n,f)==n;}
    FRESULT Seek(unsigned n){return std::fseek(f,n,SEEK_SET)?FR_DISK_ERR:FR_OK;}
    unsigned GetSize(){long pos=std::ftell(f);std::fseek(f,0,SEEK_END);long size=std::ftell(f);std::fseek(f,pos,SEEK_SET);return size;}
};
