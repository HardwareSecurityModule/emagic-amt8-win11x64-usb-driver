// SPDX-License-Identifier: Apache-2.0
// Exercise the DLL through WinMM's actual C ABI. Never load the hardware DLL.
#include "amt.h"
#define CHECK(x) do { if(!(x)){fprintf(stderr,"Contract failed at line %d: %s\n",__LINE__,#x);exit(2);} } while(0)
static MidiEntry in,out;
static Word id;
static volatile LONG requeue,blocks,count,opened,closed;
static DWORD events[64];
static void CALLBACK callback(HMIDI h,UINT msg,Word ctx,Word a,Word t){
    (void)t;
    CHECK((Word)h==123 && ctx==456);
    if(msg==MIM_OPEN)InterlockedIncrement(&opened);
    if(msg==MIM_CLOSE)InterlockedIncrement(&closed);
    if(msg==MIM_DATA){
        CHECK(count<64);
        events[count]=(DWORD)a;
        InterlockedIncrement(&count);
    }
    CHECK(msg!=MIM_LONGERROR);
    if(msg==MIM_LONGDATA){
        MIDIHDR *hdr=(MIDIHDR*)a;
        CHECK((hdr->dwFlags&(MHDR_DONE|MHDR_INQUEUE))==MHDR_DONE);
        CHECK(in(0,MIDM_CLOSE,id,0,0)==MIDIERR_STILLPLAYING);
        if(InterlockedExchange(&requeue,0))
            CHECK(!in(0,MIDM_ADDBUFFER,id,a,sizeof *hdr));
        InterlockedIncrement(&blocks);
    }
}
static void wait_count(volatile LONG *n,LONG expected){
    ULONGLONG end=GetTickCount64()+3000;
    while(*n<expected && GetTickCount64()<end) Sleep(1);
    CHECK(*n==expected);
}
static void caps(void){
    for(unsigned p=0;p<8;p++){
        MIDIINCAPSW ic;MIDIOUTCAPSW oc;WCHAR name[32];
        CHECK(!in(p,MIDM_GETDEVCAPS,0,(Word)&ic,sizeof ic));
        CHECK(!out(p,MODM_GETDEVCAPS,0,(Word)&oc,sizeof oc));
        CHECK(ic.vDriverVersion==0x0200 && oc.vDriverVersion==0x0200);
        swprintf(name,32,L"AMT8-in:%u",p+1);CHECK(!wcscmp(ic.szPname,name));
        swprintf(name,32,L"AMT8-out:%u",p+1);CHECK(!wcscmp(oc.szPname,name));
        BYTE small[10];memset(small,0xaa,sizeof small);
        CHECK(!in(p,MIDM_GETDEVCAPS,0,(Word)small,9) && small[9]==0xaa);
    }
    CHECK(in(8,MIDM_GETDEVCAPS,0,0,0)==MMSYSERR_BADDEVICEID);
    CHECK(in(0,MIDM_OPEN,0,0,0)==MMSYSERR_INVALPARAM);
}
static void limits(void){
    Word ids[65]={0};
    MIDIOPENDESC d={0};
    for(int i=0;i<64;i++)CHECK(!out(i%8,MODM_OPEN,(Word)&ids[i],(Word)&d,0));
    CHECK(out(0,MODM_OPEN,(Word)&ids[64],(Word)&d,0)==MMSYSERR_ALLOCATED);
    CHECK(!out(0,MODM_CLOSE,ids[0],0,0));
    CHECK(!out(0,MODM_OPEN,(Word)&ids[64],(Word)&d,0));
    CHECK(out(0,MODM_DATA,ids[0],0xf8,0)==MMSYSERR_INVALHANDLE);
    CHECK(out(1,MODM_DATA,ids[64],0xf8,0)==MMSYSERR_INVALHANDLE);
    CHECK(in(0,MIDM_START,ids[64],0,0)==MMSYSERR_INVALHANDLE);
    for(int i=1;i<=64;i++)CHECK(!out(i%8,MODM_CLOSE,ids[i],0,0));
}
static void buffers(void){
    MIDIOPENDESC d={.hMidi=(HMIDI)123,.dwCallback=(Word)callback,.dwInstance=456};
    Word tx=0;
    CHECK(!in(0,MIDM_OPEN,(Word)&id,(Word)&d,CALLBACK_FUNCTION));
    CHECK(opened==1 && !out(0,MODM_OPEN,(Word)&tx,(Word)&d,0));
    CHECK(out(0,MODM_DATA,tx,0xff,0)==MMSYSERR_INVALPARAM);
    CHECK(out(0,MODM_DATA,tx,0xf5,0)==MMSYSERR_INVALPARAM);
    CHECK(out(0,MODM_DATA,tx,0x7f,0)==MMSYSERR_INVALPARAM);
    BYTE b[5]={0,0,0,0,0xac};
    MIDIHDR h={.dwBufferLength=4},send={.lpData=(char*)b,.dwBufferLength=4};
    CHECK(in(0,MIDM_PREPARE,id,(Word)&h,sizeof h)==MMSYSERR_INVALPARAM);
    h.lpData=(char*)b;
    CHECK(in(0,MIDM_PREPARE,id,(Word)&h,offsetof(MIDIHDR,dwOffset)-1)==MMSYSERR_INVALPARAM);
    CHECK(!in(0,MIDM_PREPARE,id,(Word)&h,offsetof(MIDIHDR,dwOffset)));
    CHECK(!in(0,MIDM_ADDBUFFER,id,(Word)&h,sizeof h));
    CHECK(in(0,MIDM_UNPREPARE,id,(Word)&h,sizeof h)==MIDIERR_STILLPLAYING);
    requeue=1;CHECK(!in(0,MIDM_RESET,id,0,0));CHECK(blocks==1 && (h.dwFlags&MHDR_INQUEUE));
    CHECK(!in(0,MIDM_START,id,0,0));
    BYTE stream[]={0xf0,0x7d,0xf8,0,0xf7,0xc1,0x10,0,0xf2,1,2,3};
    send.lpData=(char*)stream;send.dwBufferLength=sizeof stream;
    CHECK(out(0,MODM_LONGDATA,tx,(Word)&send,sizeof send)==MIDIERR_UNPREPARED);
    CHECK(!out(0,MODM_PREPARE,tx,(Word)&send,sizeof send));
    CHECK(!out(0,MODM_LONGDATA,tx,(Word)&send,sizeof send));
    wait_count(&blocks,2);wait_count(&count,4);
    CHECK(h.dwBytesRecorded==4 && !memcmp(b,"\xf0\x7d\x00\xf7\xac",5));
    CHECK(events[0]==0xf8 && events[1]==0x10c1 && events[2]==0xc1 && events[3]==0x0201f2);
    CHECK(!out(0,MODM_RESET,tx,0,0));wait_count(&count,36);
    for(unsigned i=0;i<16;i++){
        CHECK(events[4+i*2]==0x40b0+i && events[5+i*2]==0x7bb0+i);
    }
    CHECK(!in(0,MIDM_ADDBUFFER,id,(Word)&h,sizeof h));
    BYTE part[]={0xf0,1,0xf8};
    CHECK(!out(0,MODM_UNPREPARE,tx,(Word)&send,sizeof send));
    send.lpData=(char*)part;send.dwBufferLength=sizeof part;
    CHECK(!out(0,MODM_PREPARE,tx,(Word)&send,sizeof send));
    CHECK(!out(0,MODM_LONGDATA,tx,(Word)&send,sizeof send));wait_count(&count,37);
    CHECK(!in(0,MIDM_STOP,id,0,0));CHECK(blocks==3 && h.dwBytesRecorded==2);
    CHECK(!in(0,MIDM_UNPREPARE,id,(Word)&h,sizeof h));
    CHECK(!out(0,MODM_UNPREPARE,tx,(Word)&send,sizeof send));
    CHECK(!in(0,MIDM_CLOSE,id,0,0) && closed==1);CHECK(!out(0,MODM_CLOSE,tx,0,0));
}
int main(void){
    WCHAR path[MAX_PATH];CHECK(GetModuleFileNameW(NULL,path,MAX_PATH)<MAX_PATH-30);
    wcscpy(wcsrchr(path,L'\\')+1,L"amt8-simulation.dll");
    HMODULE dll=LoadLibraryW(path);CHECK(dll);
    in=(MidiEntry)GetProcAddress(dll,"midMessage");out=(MidiEntry)GetProcAddress(dll,"modMessage");
    CHECK(in && out && GetProcAddress(dll,"DriverProc"));
    caps();limits();buffers();
    DWORD before,after;CHECK(GetProcessHandleCount(GetCurrentProcess(),&before));
    for(int i=0;i<25;i++)limits();
    CHECK(GetProcessHandleCount(GetCurrentProcess(),&after) && after<=before+2);
    printf("PASS ABI, 64 clients, stale handles, callback requeue, stop, reset, 25 lifecycles (handles %lu to %lu)\n",before,after);
    CHECK(FreeLibrary(dll));return 0;
}
