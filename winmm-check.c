// SPDX-License-Identifier: Apache-2.0
// Post-registration test: goes through winmm.dll, no custom DLL loading.
#include "amt.h"
#define PASS(expr) do { MMRESULT res=(expr); if(res){fprintf(stderr,"%s: WinMM %u\n",#expr,res);return 1;} }while(0)
static volatile LONG received;
static void CALLBACK input_callback(HMIDIIN unused,UINT msg,DWORD_PTR context,DWORD_PTR param,DWORD_PTR time){
    (void)unused; (void)context; (void)time;
    if(msg==MIM_LONGDATA && ((MIDIHDR*)param)->dwBytesRecorded) InterlockedIncrement(&received);
}
int main(int argc,char **argv){
    int countIn=0,countOut=0,ii=-1,oi=-1;
    for(UINT i=0;i<midiInGetNumDevs();i++){
        MIDIINCAPSW caps;
        if(midiInGetDevCapsW(i,&caps,sizeof caps)) continue;
        if(!wcsncmp(caps.szPname,L"AMT8-in:",8)){
            if(caps.szPname[8]!=L'1'+countIn || caps.szPname[9]) return 8; printf("%ls ",caps.szPname); countIn++;
            if(!wcscmp(caps.szPname,L"AMT8-in:4")) ii=(int)i;
        }
    }
    for(UINT i=0;i<midiOutGetNumDevs();i++){
        MIDIOUTCAPSW caps;
        if(midiOutGetDevCapsW(i,&caps,sizeof caps)) continue;
        if(!wcsncmp(caps.szPname,L"AMT8-out:",9)){
            if(caps.szPname[9]!=L'1'+countOut || caps.szPname[10]) return 9; printf("%ls ",caps.szPname); countOut++;
            if(!wcscmp(caps.szPname,L"AMT8-out:4")) oi=(int)i;
        }
    }
    printf("%u-bit WinMM: %d native inputs, %d native outputs\n",(unsigned)(8*sizeof(Word)),countIn,countOut);
    if(countIn!=8 || countOut!=8 || ii<0 || oi<0) return 2;
    if(argc==1) return 0;
    BOOL voice=!strcmp(argv[1],"voice");
    BOOL listener=!strcmp(argv[1],"listen");
    BOOL sender=!strcmp(argv[1],"request");
    if(!voice && !listener && !sender && strcmp(argv[1],"buffers")) return 3;
    HANDLE ready=NULL;
    if(listener || sender){
        ready=CreateEventW(NULL,TRUE,FALSE,L"Local\\AMT8NativeWinmmCheck");
        if(!ready || (sender && WaitForSingleObject(ready,5000)!=WAIT_OBJECT_0)) return 6;
    }
    HMIDIIN in;
    HMIDIOUT out;
    PASS(midiInOpen(&in,ii,(DWORD_PTR)input_callback,0,CALLBACK_FUNCTION));
    PASS(midiOutOpen(&out,oi,0,0,CALLBACK_NULL));
    char bytes[4096];
    MIDIHDR hdr={.lpData=bytes,.dwBufferLength=sizeof bytes};
    PASS(midiInPrepareHeader(in,&hdr,sizeof hdr));
    PASS(midiInAddBuffer(in,&hdr,sizeof hdr));
    PASS(midiInStart(in));
    if(listener) SetEvent(ready);
    if(voice || sender){
        BYTE req[]={0xf0,0x43,0x24,3,0xf7};
        MIDIHDR cmd={.lpData=(char*)req,.dwBufferLength=sizeof req};
        PASS(midiOutPrepareHeader(out,&cmd,sizeof cmd));
        PASS(midiOutLongMsg(out,&cmd,sizeof cmd));
        Sleep(1000);
        PASS(midiOutUnprepareHeader(out,&cmd,sizeof cmd));
    }
    if(listener){
        for(int n=0;n<300 && !received;n++) Sleep(10);
        Sleep(1250);
    }
    if(ready) CloseHandle(ready);
    PASS(midiInReset(in));
    PASS(midiInUnprepareHeader(in,&hdr,sizeof hdr));
    PASS(midiInClose(in));
    PASS(midiOutClose(out));
    if(voice || listener || sender){
        if(received!=1) return 7;
        BYTE *p=(BYTE*)bytes;
        if(hdr.dwBytesRecorded!=101 || p[0]!=0xf0 || p[1]!=0x43 || p[3]!=3 ||
           p[4]!=0 || p[5]!=93 || p[100]!=0xf7) return 4;
        DWORD sum=0;
        for(int j=6;j<100;j++) sum+=p[j];
        if(sum%128) return 5;
        puts("PASS Yamaha VCED via WinMM");
    }
    puts("PASS port 4 WinMM buffer and open/close");
    return 0;
}


