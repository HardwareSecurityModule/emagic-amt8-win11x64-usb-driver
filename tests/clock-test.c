// SPDX-License-Identifier: Apache-2.0
// Simulated 120 BPM / 24 PPQN. Two independent sender threads in one client.
#include "amt.h"
#define REQUIRE(x) do{ if(!(x)){fprintf(stderr,"timing test failed at %d: %s\n",__LINE__,#x);exit(1);} }while(0)
#define N 240
static LONGLONG freq,at[N],before[N],after[N],target[N];
static volatile LONG clockCount,blocks;
static MidiEntry rx,tx;
static Word portIn,portOut,dumpOut;
static BYTE dump[8192],data[8192];
static MIDIHDR header;
static LONGLONG qpc(void){
    LARGE_INTEGER v; QueryPerformanceCounter(&v);return v.QuadPart;
}
static void CALLBACK callback(HMIDI device,UINT msg,Word ctx,Word param,Word stamp){
    (void)device;(void)ctx;(void)stamp;
    if(msg==MIM_DATA && param==0xf8){
        LONG i=clockCount;
        if(i<N) at[i]=qpc();
        InterlockedIncrement(&clockCount);
    }
    if(msg==MIM_LONGDATA && ((MIDIHDR*)param)->dwBytesRecorded) InterlockedIncrement(&blocks);
}
static DWORD WINAPI bulk(void *unused){
    (void)unused;
    MIDIHDR h={.lpData=(char*)dump,.dwBufferLength=sizeof dump};
    REQUIRE(!tx(3,MODM_PREPARE,dumpOut,(Word)&h,sizeof h));
    REQUIRE(!tx(3,MODM_LONGDATA,dumpOut,(Word)&h,sizeof h));
    REQUIRE(!tx(3,MODM_UNPREPARE,dumpOut,(Word)&h,sizeof h));
    return 0;
}
static int cmp(const void *a,const void *b){
    double x=*(const double*)a,y=*(const double*)b;
    return (x>y)-(x<y);
}
static void show(const char *label,double *vals,int n){
    qsort(vals,n,sizeof(double),cmp);
    printf("%s p50=%.1f p95=%.1f p99=%.1f max=%.1f us\n",label,vals[n/2],vals[n*95/100],vals[n*99/100],vals[n-1]);
}
static void report(void){
    double values[N];
    for(int i=0;i<N;i++) values[i]=1000000.0*(before[i]-target[i])/freq;
    show("sender-late",values,N);
    for(int i=0;i<N;i++) values[i]=1000000.0*(after[i]-before[i])/freq;
    show("send-call",values,N);
    for(int i=0;i<N;i++) values[i]=1000000.0*(at[i]-before[i])/freq;
    show("call-to-callback",values,N);
    for(int i=1;i<N;i++){
        double error=1000000.0*(at[i]-at[i-1])/freq-1000000.0/48;
        values[i-1]=error<0 ? -error : error;
    }
    show("absolute-period-error",values,N-1);
}
static void wait_to(HANDLE timer,LONGLONG when){
    for(;;){
        LONGLONG ticks=when-qpc();
        if(ticks<=0) return;
        // Only the test source briefly spins to separate generator noise from delivery.
        if(ticks<freq/2500){ YieldProcessor();continue; }
        LARGE_INTEGER dt;
        dt.QuadPart=-(ticks*10000000/freq-3000);
        REQUIRE(SetWaitableTimer(timer,&dt,0,NULL,NULL,FALSE));
        REQUIRE(WaitForSingleObject(timer,3000)==WAIT_OBJECT_0);
    }
}
int main(int argc,char **argv){
    REQUIRE(argc==2 && (!strcmp(argv[1],"clock") || !strcmp(argv[1],"dump")));
    BOOL loaded=!strcmp(argv[1],"dump");
    WCHAR path[MAX_PATH];
    REQUIRE(GetModuleFileNameW(NULL,path,MAX_PATH)<MAX_PATH-30);
    wcscpy(wcsrchr(path,L'\\')+1,L"amt8-simulation.dll");
    HMODULE dll=LoadLibraryW(path); REQUIRE(dll);
    rx=(MidiEntry)GetProcAddress(dll,"midMessage");
    tx=(MidiEntry)GetProcAddress(dll,"modMessage");
    REQUIRE(rx && tx);
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); freq=f.QuadPart;
    MIDIOPENDESC d={.hMidi=(HMIDI)&portIn,.dwCallback=(Word)callback};
    REQUIRE(!rx(3,MIDM_OPEN,(Word)&portIn,(Word)&d,CALLBACK_FUNCTION));
    d.dwCallback=0;
    REQUIRE(!tx(3,MODM_OPEN,(Word)&portOut,(Word)&d,0));
    REQUIRE(!tx(3,MODM_OPEN,(Word)&dumpOut,(Word)&d,0));
    dump[0]=0xf0; dump[1]=0x7d; dump[sizeof dump-1]=0xf7;
    header.lpData=(char*)data; header.dwBufferLength=sizeof data;
    REQUIRE(!rx(3,MIDM_PREPARE,portIn,(Word)&header,sizeof header));
    REQUIRE(!rx(3,MIDM_ADDBUFFER,portIn,(Word)&header,sizeof header));
    REQUIRE(!rx(3,MIDM_START,portIn,0,0));
    HANDLE timer=CreateWaitableTimerExW(NULL,NULL,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    REQUIRE(timer);
    HANDLE sender=NULL;
    LONGLONG origin=qpc()+freq/20;
    for(int i=0;i<N;i++){
        target[i]=origin+(i*freq)/48;
        if(loaded && i==24){sender=CreateThread(NULL,0,bulk,NULL,0,NULL); REQUIRE(sender);}
        wait_to(timer,target[i]);
        before[i]=qpc();
        REQUIRE(!tx(3,MODM_DATA,portOut,0xf8,0));
        after[i]=qpc();
    }
    if(sender){REQUIRE(WaitForSingleObject(sender,5000)==WAIT_OBJECT_0);CloseHandle(sender);}
    Sleep(100);
    REQUIRE(clockCount==N && blocks==loaded);
    if(loaded) REQUIRE(header.dwBytesRecorded==sizeof data && !memcmp(data,dump,sizeof data));
    printf("%s: %ld clocks, %ld verified dumps\n",argv[1],clockCount,blocks);
    report();
    CloseHandle(timer);
    REQUIRE(!rx(3,MIDM_RESET,portIn,0,0));
    REQUIRE(!rx(3,MIDM_UNPREPARE,portIn,(Word)&header,sizeof header));
    REQUIRE(!rx(3,MIDM_CLOSE,portIn,0,0));
    REQUIRE(!tx(3,MODM_CLOSE,dumpOut,0,0));
    REQUIRE(!tx(3,MODM_CLOSE,portOut,0,0));
    FreeLibrary(dll);
    return 0;
}
