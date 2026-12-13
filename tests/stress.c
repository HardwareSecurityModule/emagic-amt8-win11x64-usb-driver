// SPDX-License-Identifier: Apache-2.0
// Hardware-free driver-entry test. Never loads the USB build.
#include "amt.h"
#define DIE(x) do{if(!(x)){fprintf(stderr,"Check failed at %d: %s\n",__LINE__,#x);exit(2);}}while(0)
enum { PORTS=8, MAX_NOTES=12000, BULK=8192 };
static BOOL all_music;
static unsigned notes=2202;
typedef struct {
    Word input,output;
    MIDIHDR hdr;
    BYTE data[BULK];
    volatile LONG count,errors;
    DWORD latency[MAX_NOTES];
    DWORD elapsed;
} Channel;
static Channel ch[PORTS];
static MidiEntry rx,tx;
static HANDLE start;
static BYTE payload[BULK];
static LARGE_INTEGER freq;
enum { TICKS=96 };
static LONGLONG arrivals[TICKS],departures[TICKS];
static volatile LONG ticks;
static Word clock_out;
static LONGLONG qpc(void){ LARGE_INTEGER v; QueryPerformanceCounter(&v); return v.QuadPart; }
static DWORD WINAPI clock_source(void *unused){
    (void)unused;
    WaitForSingleObject(start,INFINITE);
    LONGLONG origin=qpc()+freq.QuadPart/20;
    for(int i=0;i<TICKS;i++){
        LONGLONG target=origin+i*freq.QuadPart/48;
        while(qpc()<target) Sleep(1);
        departures[i]=qpc();
        DIE(!tx(0,MODM_DATA,clock_out,0xf8,0));
    }
    return 0;
}
static DWORD short_message(unsigned port,unsigned i){
    DWORD note=(36+(i/3)%60)<<8;
    if(i%3==0) return 0x640090 | port | note;
    if(i%3==1) return 0xb0 | port | ((i%128)<<8) | (((i/128)%128)<<16);
    return 0x400080 | port | note;
}
static void CALLBACK on_data(HMIDI ignored,UINT kind,Word instance,Word p,Word stamp){
    (void)ignored;(void)stamp;
    Channel *s=&ch[instance];
    if(kind==MIM_DATA){
        if(!instance && p==0xf8){
            LONG i=ticks;
            if(i<TICKS)arrivals[i]=qpc();
            InterlockedIncrement(&ticks);
            return;
        }
        DWORD n=(DWORD)s->count;
        if((!instance && !all_music) || p!=short_message((unsigned)instance,n)) InterlockedIncrement(&s->errors);
        InterlockedIncrement(&s->count);
    }else if(kind==MIM_LONGDATA){
        if(((MIDIHDR*)p)->dwBytesRecorded){
            if(all_music || instance) InterlockedIncrement(&s->errors);
            InterlockedIncrement(&s->count);
        }
    }else if(kind==MIM_LONGERROR || kind==MIM_ERROR) InterlockedIncrement(&s->errors);
}
static DWORD WINAPI push(void *arg){
    unsigned i=(unsigned)(Word)arg;
    Channel *s=ch+i;
    WaitForSingleObject(start,INFINITE);
    DWORD t=monotonic_ms();
    if(!i && !all_music){
        MIDIHDR hdr={.lpData=(char*)payload,.dwBufferLength=BULK};
        DIE(!tx(0,MODM_PREPARE,s->output,(Word)&hdr,sizeof hdr));
        DIE(!tx(0,MODM_LONGDATA,s->output,(Word)&hdr,sizeof hdr));
        DIE(!tx(0,MODM_UNPREPARE,s->output,(Word)&hdr,sizeof hdr));
    }else{
        Sleep(25);
        for(unsigned n=0;n<notes;n++){
            DWORD msg=short_message(i,n);
            LARGE_INTEGER a,b;
            QueryPerformanceCounter(&a);
            DIE(!tx(i,MODM_DATA,s->output,msg,0));
            QueryPerformanceCounter(&b);
            s->latency[n]=(DWORD)((b.QuadPart-a.QuadPart)*1000000/freq.QuadPart);
        }
    }
    s->elapsed=monotonic_ms()-t;
    return 0;
}
static int compare(const void *a,const void *b){
    DWORD x=*(const DWORD*)a,y=*(const DWORD*)b;
    return (x>y)-(x<y);
}
int main(int argc,char **argv){
    DIE(argc==1 || (argc==2 && !strcmp(argv[1],"all-music")));
    all_music=argc==2;
    if(all_music)notes=MAX_NOTES;
    WCHAR path[MAX_PATH];
    DIE(GetModuleFileNameW(NULL,path,MAX_PATH)<MAX_PATH-30);
    wcscpy(wcsrchr(path,L'\\')+1,L"amt8-simulation.dll");
    HMODULE dll=LoadLibraryW(path);
    DIE(dll);
    rx=(MidiEntry)GetProcAddress(dll,"midMessage");
    tx=(MidiEntry)GetProcAddress(dll,"modMessage");
    DIE(rx && tx);
    QueryPerformanceFrequency(&freq);
    start=CreateEventW(NULL,TRUE,FALSE,NULL);
    HANDLE threads[PORTS];
    for(unsigned i=0;i<PORTS;i++){
        Channel *s=ch+i;
        MIDIOPENDESC desc={.hMidi=(HMIDI)s,.dwCallback=(Word)on_data,.dwInstance=i};
        DIE(!rx(i,MIDM_OPEN,(Word)&s->input,(Word)&desc,CALLBACK_FUNCTION));
        DIE(!tx(i,MODM_OPEN,(Word)&s->output,(Word)&desc,0));
        s->hdr.lpData=(char*)s->data; s->hdr.dwBufferLength=BULK;
        DIE(!rx(i,MIDM_PREPARE,s->input,(Word)&s->hdr,sizeof s->hdr));
        DIE(!rx(i,MIDM_ADDBUFFER,s->input,(Word)&s->hdr,sizeof s->hdr));
        DIE(!rx(i,MIDM_START,s->input,0,0));
        threads[i]=CreateThread(NULL,0,push,(void*)(Word)i,0,NULL); DIE(threads[i]);
    }
    MIDIOPENDESC clock_desc={0};
    DIE(!tx(0,MODM_OPEN,(Word)&clock_out,(Word)&clock_desc,0));
    HANDLE clock_thread=CreateThread(NULL,0,clock_source,NULL,0,NULL);
    DIE(clock_thread);
    payload[0]=0xf0; payload[BULK-1]=0xf7;
    for(int i=1;i<BULK-1;i++) payload[i]=i%128;
    SetEvent(start);
    DIE(WaitForMultipleObjects(PORTS,threads,TRUE,30000)==WAIT_OBJECT_0);
    DIE(WaitForSingleObject(clock_thread,5000)==WAIT_OBJECT_0);
    CloseHandle(clock_thread);
    Sleep(200);
    DIE(ticks==TICKS);
    DWORD delay[TICKS],jitter[TICKS-1];
    for(int i=0;i<TICKS;i++){
        DIE(arrivals[i]>=departures[i]);
        delay[i]=(DWORD)((arrivals[i]-departures[i])*1000000/freq.QuadPart);
        if(i)jitter[i-1]=(DWORD)(llabs(arrivals[i]-arrivals[i-1]-freq.QuadPart/48)*1000000/freq.QuadPart);
    }
    qsort(delay,TICKS,sizeof(DWORD),compare);
    qsort(jitter,TICKS-1,sizeof(DWORD),compare);
    printf("Mixed load: %ld clocks, callback p95 %lu us max %lu us, interval error p95 %lu us max %lu us\n",
        ticks,delay[TICKS*95/100],delay[TICKS-1],jitter[(TICKS-1)*95/100],jitter[TICKS-2]);
    DIE(!tx(0,MODM_CLOSE,clock_out,0,0));
    int failed=0;
    for(unsigned i=0;i<PORTS;i++){
        Channel *s=ch+i;
        CloseHandle(threads[i]);
        qsort(s->latency,notes,sizeof(DWORD),compare);
        printf("Port %u: %ld received, %ld errors, %lu ms, send p99 %lu us, max %lu us\n",
            i+1,s->count,s->errors,s->elapsed,s->latency[notes*99/100],s->latency[notes-1]);
        if(s->count!=(LONG)((i || all_music)?notes:1) || s->errors) failed=1;
        if(!all_music && !i && (s->hdr.dwBytesRecorded!=BULK || memcmp(payload,s->data,BULK))) failed=1;
        DIE(!rx(i,MIDM_RESET,s->input,0,0));
        DIE(!rx(i,MIDM_UNPREPARE,s->input,(Word)&s->hdr,sizeof s->hdr));
        DIE(!rx(i,MIDM_CLOSE,s->input,0,0));
        DIE(!tx(i,MODM_CLOSE,s->output,0,0));
    }
    CloseHandle(start);
    FreeLibrary(dll);
    return failed;
}
