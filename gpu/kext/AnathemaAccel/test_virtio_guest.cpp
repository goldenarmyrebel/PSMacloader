// Stream qtest commands through the diskless Python runner.
#include "VirtioQueue.h"
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cstring>
struct TestIO {
    uint32_t page[1024]={};
    uint32_t *words(){return page;}
    unsigned cmd(const char *fmt,...) {
        va_list args;
        va_start(args,fmt);
        vprintf(fmt,args);
        va_end(args);
        puts(""); fflush(stdout);
        char line[128];
        if (!fgets(line,sizeof line,stdin) || strncmp(line,"OK",2)) exit(2);
        return unsigned(strtoul(line+2,nullptr,0));
    }
    unsigned configRead32(unsigned n){
        cmd("outl 0xcf8 0x%x",0x80002000+n);
        return cmd("inl 0xcfc");
    }
    unsigned configRead8(unsigned n){return (configRead32(n&~3u)>>(8*(n%4)))&255;}
    unsigned r8(unsigned n){return cmd("readb 0x%x",0xe0000000+n);}
    unsigned r16(unsigned n){return cmd("readw 0x%x",0xe0000000+n);}
    unsigned r32(unsigned n){return cmd("readl 0x%x",0xe0000000+n);}
    void w8(unsigned n,unsigned v){cmd("writeb 0x%x %u",0xe0000000+n,v);}
    void w16(unsigned n,unsigned v){cmd("writew 0x%x %u",0xe0000000+n,v);}
    void w32(unsigned n,unsigned v){cmd("writel 0x%x %u",0xe0000000+n,v);}
    bool publish(){
        for(unsigned i=0;i<8;i++) cmd("writel 0x%x %u",0x100000+i*4,page[i]);
        for(unsigned i=64;i<70+((page[2]-24)/4);i++) cmd("writel 0x%x %u",0x100000+i*4,page[i]);
        cmd("writel 0x100080 %u",page[32]);
        return true;
    }
    bool consume(){
        page[40]=cmd("readl 0x1000a0");
        if ((page[40]>>16)!=page[66]) return true;
        unsigned n=(page[66]-1)%8;
        for(unsigned i=41+2*n;i<43+2*n;i++) page[i]=cmd("readl 0x%x",0x100000+i*4);
        for(unsigned i=128;i<134;i++) page[i]=cmd("readl 0x%x",0x100000+i*4);
        if(page[64]==0x206) for(unsigned i=256;i<272;i++) page[i]=cmd("readl 0x%x",0x100000+i*4);
        return true;
    }
    void pause(){}
};
int main(){
    TestIO io;
    zenvirt::Layout l{};
    zenvirt::Queue<TestIO> q{io,0x100000};
    if(!zenvirt::layout(io,l)) return 3;
    if(!q.setup(l)) return 4;
    if(!zenvirt::render(q,0x100400)) return 10+q.seq;
    return 0;
}
