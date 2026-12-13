// SPDX-License-Identifier: Apache-2.0
// Physical MIDI clock test. Dedicated cable AMT8 OUT 8 -> IN 8 ONLY.
#include "amt.h"
#define REQUIRE(x) do{ if(!(x)){fprintf(stderr,"timing test failed at %d: %s\n",__LINE__,#x);exit(1);} }while(0)
#ifdef DIRECT
#include "direct.h"
#endif
#define N 2400
static BOOL controls;
static int total=240, hz=48;
static DWORD musical(unsigned index){
    if(index%3==1) return 0x16bf | (((index/3)%128)<<16);
    DWORD key=(48+((index/3)%24))<<8;
    return (index%3==0 ? 0x64009f : 0x40008f) | key;
}
static LONGLONG freq,at[N],before[N],after[N],target[N];
static volatile LONG clockCount,blocks;
static HMIDIIN portIn;
static HMIDIOUT portOut,dumpOut;
static volatile LONG cable,armed,bad;
static BYTE dump[8192],data[8192];
static MIDIHDR header;
static LONGLONG qpc(void){
    LARGE_INTEGER v; QueryPerformanceCounter(&v);return v.QuadPart;
}
static void CALLBACK callback(HMIDI device,UINT msg,Word ctx,Word param,Word stamp){
    (void)device;(void)ctx;(void)stamp;
    if(msg==MIM_DATA && param==0x3516bf) InterlockedIncrement(&cable);
    if(msg==MIM_LONGERROR || msg==MIM_ERROR) InterlockedIncrement(&bad);
    if(armed && msg==MIM_DATA && ((controls && (param&255)<0xf0) || (!controls && param==0xf8))){
        if(controls && (param&0xffffff)!=musical((unsigned)clockCount)) InterlockedIncrement(&bad);
        LONG i=clockCount;
        if(i<N) at[i]=qpc();
        InterlockedIncrement(&clockCount);
    }
    if(msg==MIM_LONGDATA && ((MIDIHDR*)param)->dwBytesRecorded) InterlockedIncrement(&blocks);
}
static DWORD WINAPI bulk(void *unused){
    (void)unused; DWORD began=monotonic_ms();
    MIDIHDR h={.lpData=(char*)dump,.dwBufferLength=sizeof dump};
    REQUIRE(!midiOutPrepareHeader(dumpOut,&h,sizeof h));
    REQUIRE(!midiOutLongMsg(dumpOut,&h,sizeof h));
    printf("Bulk elapsed %lu ms\n",monotonic_ms()-began);
    REQUIRE(!midiOutUnprepareHeader(dumpOut,&h,sizeof h));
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
    for(int i=0;i<total;i++) values[i]=1000000.0*(before[i]-target[i])/freq;
    show("sender-late",values,total);
    for(int i=0;i<total;i++) values[i]=1000000.0*(after[i]-before[i])/freq;
    show("send-call",values,total);
    for(int i=0;i<total;i++) values[i]=1000000.0*(at[i]-before[i])/freq;
    show("call-to-callback",values,total);
    for(int i=1;i<total;i++){
        double error=1000000.0*(at[i]-at[i-1])/freq-1000000.0/hz;
        values[i-1]=error<0 ? -error : error;
    }
    show("absolute-period-error",values,total-1);
    for(int i=1;i<total;i++){
        double delta=1000000.0*((at[i]-before[i])-(at[i-1]-before[i-1]))/freq;
        values[i-1]=delta<0 ? -delta : delta;
    }
    show("absolute-roundtrip-change",values,total-1);
    // Split the same callback interval, preserving the sign of each term.
    // A late send may be followed by a short catch-up interval.
    int worst=1;
    LONGLONG peak=0;
    for(int i=1;i<total;i++){
        LONGLONG delta=(at[i]-at[i-1])-(target[i]-target[i-1]);
        if(llabs(delta)>peak){peak=llabs(delta);worst=i;}
    }
    int i=worst;
    double us=1000000.0/freq;
    double sender=us*((before[i]-before[i-1])-(target[i]-target[i-1]));
    double path=us*((at[i]-before[i])-(at[i-1]-before[i-1]));
    printf("worst interval ending at event %d: error=%+.1f sender=%+.1f roundtrip-change=%+.1f us\n",
           i+1,sender+path,sender,path);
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
    if(argc!=3 || strcmp(argv[1],"--cable-out8-to-in8") ||
       (strcmp(argv[2],"check") && strcmp(argv[2],"clock") && strcmp(argv[2],"dump") && strcmp(argv[2],"play"))){
        fprintf(stderr,"Only use with an isolated OUT 8 to IN 8 cable: --cable-out8-to-in8 check|clock|dump|play\n");return 2;
    }
    BOOL loaded=!strcmp(argv[2],"dump");
    controls=!strcmp(argv[2],"play");
    if(controls){total=N;hz=500;}
#ifdef DIRECT
    direct_load();
#else
    int input=-1,output=-1;
    for(UINT i=0;i<midiInGetNumDevs();i++){
        MIDIINCAPSW caps;
        if(!midiInGetDevCapsW(i,&caps,sizeof caps) && !wcscmp(caps.szPname,L"AMT8-in:8")){
            REQUIRE(input==-1); input=i;
        }
    }
    for(UINT i=0;i<midiOutGetNumDevs();i++){
        MIDIOUTCAPSW caps;
        if(!midiOutGetDevCapsW(i,&caps,sizeof caps) && !wcscmp(caps.szPname,L"AMT8-out:8")){
            REQUIRE(output==-1); output=i;
        }
    }
    REQUIRE(input!=-1 && output!=-1);
#endif
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);freq=f.QuadPart;
    REQUIRE(!midiInOpen(&portIn,input,(Word)callback,0,CALLBACK_FUNCTION));
    REQUIRE(!midiOutOpen(&portOut,output,0,0,0));
    REQUIRE(!midiOutOpen(&dumpOut,output,0,0,0));
    dump[0]=0xf0;dump[1]=0x7d;dump[sizeof dump-1]=0xf7;
    for(unsigned i=2;i<sizeof dump-1;i++) dump[i]=i%128;
    header.lpData=(char*)data;header.dwBufferLength=sizeof data;
    REQUIRE(!midiInPrepareHeader(portIn,&header,sizeof header));
    REQUIRE(!midiInAddBuffer(portIn,&header,sizeof header));
    REQUIRE(!midiInStart(portIn));
    Sleep(100);
    REQUIRE(!midiOutShortMsg(portOut,0x3516bf));
    Sleep(300);
    printf("Physical port 8: %ld probe echoes\n",cable);
    BOOL valid=cable==1;
    if(valid && strcmp(argv[2],"check")){
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
        if(!controls) REQUIRE(!midiOutShortMsg(portOut,0xfa));
        InterlockedExchange(&armed,1);
        HANDLE timer=CreateWaitableTimerExW(NULL,NULL,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        REQUIRE(timer);
        HANDLE sender=NULL;
        LONGLONG origin=qpc()+freq/20;
        for(int i=0;i<total;i++){
            target[i]=origin+(i*freq)/hz;
            if(loaded && i==24){sender=CreateThread(NULL,0,bulk,NULL,0,NULL); REQUIRE(sender);}
            wait_to(timer,target[i]);
            before[i]=qpc();
            REQUIRE(!midiOutShortMsg(portOut,controls ? musical(i) : 0xf8));
            after[i]=qpc();
        }
        if(sender){REQUIRE(WaitForSingleObject(sender,5000)==WAIT_OBJECT_0);CloseHandle(sender);}
        if(!controls) REQUIRE(!midiOutShortMsg(portOut,0xfc));
        Sleep(500);
        InterlockedExchange(&armed,0);
        printf("%s: %ld events, %ld dumps, %lu bytes, %ld errors\n",argv[2],clockCount,blocks,header.dwBytesRecorded,bad);
        valid=clockCount==total && !bad && blocks==loaded && (!loaded ||
            (header.dwBytesRecorded==sizeof data && !memcmp(data,dump,sizeof data)));
        if(clockCount==total) report();
        CloseHandle(timer);
    }
    REQUIRE(!midiInReset(portIn));
    REQUIRE(!midiInUnprepareHeader(portIn,&header,sizeof header));
    REQUIRE(!midiInClose(portIn));
    REQUIRE(!midiOutClose(dumpOut));
    REQUIRE(!midiOutClose(portOut));
#ifdef DIRECT
    REQUIRE(FreeLibrary(direct_module));
#endif
    return valid ? 0:3;
}
