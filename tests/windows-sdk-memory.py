"""Use a separate Clang caller to verify three Win64 memory intrinsics."""
from pathlib import Path
import subprocess as sp
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve(strict=True)
source = Path(__file__).resolve().parents[1] / "src/os/windows/sdk_memory.c"
client = r"""
#include <stdint.h>
#include <stdio.h>
#include <windows.h>
#include <string.h>

long long exchange64(volatile long long *,long long) __asm__("_InterlockedExchange64");
void *exchange_ptr(void *volatile *,void *) __asm__("_InterlockedExchangePointer");
void fill(unsigned char *,unsigned char,uint64_t) __asm__("__stosb");

enum { workers=6, rounds=12000, count=workers*rounds };
static volatile long long shared=0;
static void *volatile address=NULL;
static long long old_values[count];
static void *old_pointers[count];
static unsigned char ids[count];
static DWORD WINAPI run_worker(void *arg) {
    unsigned base=(unsigned)(uintptr_t)arg*rounds;
    for (unsigned j=base;j<base+rounds;++j) {
        old_values[j]=exchange64(&shared,((long long)(j+1)<<32)|(j+1));
        old_pointers[j]=exchange_ptr(&address,ids+j);
    }
    return 0;
}
static unsigned char seen[count+1], pointers[count+1];
int main(void) {
    volatile long long x=0x1234567887654321LL;
    if(exchange64(&x,-1)!=0x1234567887654321LL || x!=-1) return 6;
    int a, b;
    void *volatile p=&a;
    if(exchange_ptr(&p,&b)!=&a || p!=&b) return 7;
    if(exchange_ptr(&p,NULL)!=&b || p) return 8;
    unsigned char data[1056], expected[1056];
    for (unsigned n=0;n<=1024;++n) {
        unsigned offset=1+n%16;
        memset(data,0x55,sizeof(data));
        memset(expected,0x55,sizeof(expected));
        memset(expected+offset,(int)(n%256),n);
        fill(data+offset,(unsigned char)n,n);
        if (memcmp(data,expected,sizeof(data))) return 1;
    }
    HANDLE h[workers];
    for(unsigned i=0;i<workers;++i) {
        h[i]=CreateThread(NULL,0,run_worker,(void*)(uintptr_t)i,0,NULL);
        if(!h[i])return 2;
    }
    if(WaitForMultipleObjects(workers,h,TRUE,15000)!=WAIT_OBJECT_0)return 3;
    for(unsigned i=0;i<workers;++i)CloseHandle(h[i]);
    for(unsigned i=0;i<=count;++i) {
        uint64_t value=i==count?shared:old_values[i];
        unsigned v=(unsigned)value;
        if(v>count || (value>>32)!=v || seen[v]++)return 4;
        void *p=i==count?address:old_pointers[i];
        uintptr_t k=p?(uintptr_t)p-(uintptr_t)ids+1:0;
        if(k>count || (p && !k) || pointers[k]++)return 5;
    }
    puts("72000 integer and pointer exchanges each, 1025 fills OK");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    def run(*cmd):
        sp.run(cmd, check=True, cwd=tmp, timeout=30)
    Path(tmp, "client.c").write_text(client)
    run("clang-cl", "/nologo", "/O2", "/MT", "/c", "client.c")
    syms = sp.check_output(["llvm-nm", "--undefined-only", "client.obj"], cwd=tmp, text=True)
    names = {line.split()[-1] for line in syms.splitlines() if line.strip()}
    if not {"_InterlockedExchange64", "_InterlockedExchangePointer", "__stosb"} <= names:
        raise RuntimeError("The client must call each external function")
    for opt in ("-O0", "-O3"):
        run(compiler, opt, "--cache=off", "-D_WIN64", "-D_M_X64=100", "-c", source, "-o", "memory.obj")
        run("clang-cl", "/nologo", "-fuse-ld=lld", "client.obj", "memory.obj", "/Fecheck.exe")
        run(Path(tmp, "check.exe"))
        print(opt, "Win64 memory checks passed")
