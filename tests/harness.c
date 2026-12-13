// SPDX-License-Identifier: Apache-2.0
#include "amt.h"
#define CHECK(x) do { if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(2);} }while(0)
#define OK(x) do { DWORD rc=(x); if(rc){fprintf(stderr,"FAIL line %d result %lu: %s\n",__LINE__,rc,#x);exit(3);} }while(0)
static MidiEntry in,out;
typedef struct {
    Word id;
    unsigned port;
    volatile LONG used,blocks,errors,shorts,done;
    DWORD notes[16];
    BYTE data[70000];
    MIDIHDR headers[20];
    BYTE buffers[20][4096];
} Stream;
static Stream a,b,c,tx;
static void CALLBACK callback(HMIDI h,UINT type,Word context,Word x,Word stamp){
    (void)h; (void)stamp;
    Stream *s=(Stream*)context;
    if(type==MIM_LONGDATA || type==MIM_LONGERROR){
        MIDIHDR *mh=(MIDIHDR*)x;
        CHECK(mh->dwFlags&MHDR_DONE);
        CHECK(!(mh->dwFlags&MHDR_INQUEUE));
        CHECK(s->used+mh->dwBytesRecorded<=sizeof s->data);
        memcpy(s->data+s->used,mh->lpData,mh->dwBytesRecorded);
        InterlockedExchangeAdd(&s->used,mh->dwBytesRecorded);
        if(type==MIM_LONGERROR) InterlockedIncrement(&s->errors);
        InterlockedIncrement(&s->blocks);
    }
    if(type==MIM_DATA){
        if(s->shorts<16) s->notes[s->shorts]=(DWORD)x;
        InterlockedIncrement(&s->shorts);
    }
    if(type==MOM_DONE) InterlockedIncrement(&s->done);
}
static void connect_port(Stream *s,unsigned port,BOOL input){
    s->port=port;
    MIDIOPENDESC desc={.hMidi=(HMIDI)s,.dwCallback=(Word)callback,.dwInstance=(Word)s};
    OK((input ? in:out)(port,input ? MIDM_OPEN:MODM_OPEN,(Word)&s->id,(Word)&desc,CALLBACK_FUNCTION));
    CHECK(s->id);
}
static void listen_on(Stream *s,unsigned port,unsigned count,DWORD len){
    connect_port(s,port,TRUE);
    for(unsigned i=0;i<count;i++){
        MIDIHDR *h=s->headers+i;
        h->lpData=(char*)s->buffers[i]; h->dwBufferLength=len;
        CHECK(in(port,MIDM_ADDBUFFER,s->id,(Word)h,sizeof *h)==MIDIERR_UNPREPARED);
        OK(in(port,MIDM_PREPARE,s->id,(Word)h,sizeof *h));
        OK(in(port,MIDM_ADDBUFFER,s->id,(Word)h,sizeof *h));
        CHECK(in(port,MIDM_ADDBUFFER,s->id,(Word)h,sizeof *h)==MIDIERR_STILLPLAYING);
    }
    CHECK(in(port,MIDM_CLOSE,s->id,0,0)==MIDIERR_STILLPLAYING);
    OK(in(port,MIDM_START,s->id,0,0));
}
static void end_stream(Stream *s,unsigned count){
    OK(in(s->port,MIDM_RESET,s->id,0,0));
    for(unsigned i=0;i<count;i++){
        MIDIHDR *h=s->headers+i;
        CHECK(h->dwFlags&MHDR_DONE);
        OK(in(s->port,MIDM_UNPREPARE,s->id,(Word)h,sizeof *h));
    }
    OK(in(s->port,MIDM_CLOSE,s->id,0,0));
}
static void write_long(BYTE *bytes,DWORD n){
    MIDIHDR h={.lpData=(char*)bytes,.dwBufferLength=n};
    LONG done=tx.done;
    OK(out(tx.port,MODM_PREPARE,tx.id,(Word)&h,sizeof h));
    OK(out(tx.port,MODM_LONGDATA,tx.id,(Word)&h,sizeof h));
    CHECK(tx.done==done+1 && (h.dwFlags & MHDR_DONE));
    OK(out(tx.port,MODM_UNPREPARE,tx.id,(Word)&h,sizeof h));
}
static void wait_for(volatile LONG *val,LONG target,DWORD ms){
    ULONGLONG deadline=GetTickCount64()+ms;
    while(*val<target && GetTickCount64()<deadline) Sleep(2);
    if(*val<target) fprintf(stderr,"expected %ld got %ld\n",target,*val);
    CHECK(*val>=target);
}
static void validate_voice(Stream *s){
    wait_for(&s->used,101,3000);
    BYTE *p=s->data;
    CHECK(s->used==101 && p[0]==0xf0 && p[1]==0x43 && p[3]==3 && p[4]==0 && p[5]==93 && p[100]==0xf7);
    int sum=0;
    for(int i=6;i<100;i++) sum+=p[i];
    CHECK(!(sum&127) && !s->errors);
    printf("PASS %u-bit: 101-byte Yamaha VCED on IN 4, checksum valid\n",(unsigned)(8*sizeof(Word)));
}
static void run_sim(void){
    listen_on(&a,3,20,4096);
    listen_on(&b,3,20,4096);
    listen_on(&c,6,2,128);
    connect_port(&tx,3,FALSE);
    OK(out(3,MODM_DATA,tx.id,0x643c90,0));
    BYTE notes[]={0x3d,0x65,0x3e,0x66,0xf0,0x7d,0xf8,1,0xf7};
    write_long(notes,sizeof notes);
    wait_for(&b.blocks,1,1000);
    CHECK(a.used==4 && a.data[0]==0xf0 && a.data[3]==0xf7);
    CHECK(a.shorts==4 && a.notes[0]==0x643c90 && a.notes[1]==0x653d90 && a.notes[2]==0x663e90 && a.notes[3]==0xf8);
    BYTE bad[]={0xf0,4,0x90,0x40,0x7f};
    write_long(bad,sizeof bad);
    wait_for(&b.errors,1,1000);
    CHECK(a.errors==1);
    static BYTE bulk[65536];
    bulk[0]=0xf0; bulk[65535]=0xf7;
    for(int i=1;i<65535;i++) bulk[i]=i%128;
    write_long(bulk,sizeof bulk);
    wait_for(&b.used,65542,2000);
    CHECK(!memcmp(a.data+6,bulk,sizeof bulk) && !memcmp(b.data+6,bulk,sizeof bulk));
    CHECK(c.blocks==0 && c.shorts==0);
    OK(out(3,MODM_CLOSE,tx.id,0,0));
    end_stream(&a,20); end_stream(&b,20); end_stream(&c,2);
    puts("PASS 64 KiB, fanout, isolation, realtime, running status, malformed SysEx and reset");
}

static void pair_test(BOOL hardware,BOOL listener,BOOL recovery){
    HANDLE ready=CreateEventA(NULL,TRUE,FALSE,"Local\\AMT8NativeV2ProbeReady");
    HANDLE done=CreateEventA(NULL,TRUE,FALSE,"Local\\AMT8NativeV2ProbeDone");
    CHECK(ready && done);
    if(listener){
        listen_on(&a,3,8,4096);
        SetEvent(ready);
        if(hardware) validate_voice(&a);
        else {wait_for(&a.used,101,5000); CHECK(a.data[0]==0xf0 && a.data[100]==0xf7);}
        SetEvent(done);
        // Deliberately leave the simulation leader mutex owned at process exit.
        if(recovery)ExitProcess(0);
        Sleep(150);
        end_stream(&a,8);
    }else{
        CHECK(WaitForSingleObject(ready,6000)==WAIT_OBJECT_0);
        listen_on(&a,3,8,4096);
        connect_port(&tx,3,FALSE);
        if(hardware){
            BYTE request[]={0xf0,0x43,0x24,3,0xf7};
            write_long(request,sizeof request);
            validate_voice(&a);
        }else{
            BYTE sample[101]={0xf0,0x7d};
            sample[100]=0xf7;
            write_long(sample,101);
            wait_for(&a.used,101,2000);
            CHECK(!memcmp(a.data,sample,101));
        }
        CHECK(WaitForSingleObject(done,3000)==WAIT_OBJECT_0);
        if(recovery){
            Sleep(500);
            OK(out(3,MODM_DATA,tx.id,0x456790,0));
            wait_for(&a.shorts,1,3000);
            CHECK(a.notes[0]==0x456790);
            puts("PASS surviving process resumed delivery after owner exit");
        }
        OK(out(3,MODM_CLOSE,tx.id,0,0));
        end_stream(&a,8);
    }
    CloseHandle(done); CloseHandle(ready);
    puts("PASS shared process test");
}
int main(int argc,char **argv){
    CHECK(argc==2);
    BOOL hardware=!strcmp(argv[1],"voice-rx") || !strcmp(argv[1],"voice-tx");
    WCHAR path[MAX_PATH];
    CHECK(GetModuleFileNameW(NULL,path,MAX_PATH)<MAX_PATH-30);
    wcscpy(wcsrchr(path,L'\\')+1,hardware ? L"amt8-native.dll":L"amt8-simulation.dll");
    HMODULE dll=LoadLibraryW(path);
    CHECK(dll);
    in=(MidiEntry)GetProcAddress(dll,"midMessage");
    out=(MidiEntry)GetProcAddress(dll,"modMessage");
    CHECK(in && out && in(0,MIDM_GETNUMDEVS,0,0,0)==8 && out(0,MODM_GETNUMDEVS,0,0,0)==8);
    for(unsigned i=0;i<8;i++){
        MIDIINCAPSW ic; MIDIOUTCAPSW oc;
        OK(in(i,MIDM_GETDEVCAPS,0,(Word)&ic,sizeof ic));
        OK(out(i,MODM_GETDEVCAPS,0,(Word)&oc,sizeof oc));
        CHECK(ic.szPname[0]=='A' && oc.wTechnology==MOD_MIDIPORT);
    }
    if(!strcmp(argv[1],"sim")) run_sim();
    else if(!strcmp(argv[1],"recover-rx") || !strcmp(argv[1],"recover-tx")) pair_test(FALSE,strstr(argv[1],"-rx")!=NULL,TRUE);
    else if(hardware || !strcmp(argv[1],"sim-rx") || !strcmp(argv[1],"sim-tx"))
        pair_test(hardware,strstr(argv[1],"-rx")!=NULL,FALSE);
    else return 4;
    FreeLibrary(dll);
    return 0;
}
