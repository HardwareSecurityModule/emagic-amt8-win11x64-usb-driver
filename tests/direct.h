// SPDX-License-Identifier: Apache-2.0
// Direct, unregistered port 8 only. Avoid invoking the installed WinMM MIDI driver.
static MidiEntry direct_in,direct_out;
static HMODULE direct_module;
static BOOL idle(void){
    HANDLE token;
    TOKEN_STATISTICS stats;
    DWORD size;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return FALSE;
    BOOL ok=GetTokenInformation(token,TokenStatistics,&stats,sizeof stats,&size);
    CloseHandle(token);
    if(!ok)return FALSE;
    const WCHAR *versions[]={L"v32",L"v2"};
    for(int i=0;i<2;i++){
        WCHAR name[160];
        swprintf(name,160,L"Local\\AmtNative.086A.%ls.%08lx%08lx.0",versions[i],
            (DWORD)stats.AuthenticationId.HighPart,stats.AuthenticationId.LowPart);
        HANDLE map=OpenFileMappingW(FILE_MAP_READ,FALSE,name);
        if(map){CloseHandle(map);fprintf(stderr,"AMT8 %ls bus active, skipping hardware\n",versions[i]);return FALSE;}
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return FALSE;
    }
    return TRUE;
}
static void direct_load(void){
    WCHAR path[MAX_PATH];
    REQUIRE(idle());
    REQUIRE(GetModuleFileNameW(NULL,path,MAX_PATH)<MAX_PATH-30);
    wcscpy(wcsrchr(path,L'\\')+1,L"amt8-native.dll");
    direct_module=LoadLibraryW(path); REQUIRE(direct_module);
    direct_in=(MidiEntry)GetProcAddress(direct_module,"midMessage");
    direct_out=(MidiEntry)GetProcAddress(direct_module,"modMessage");
    REQUIRE(direct_in && direct_out);
    MIDIINCAPSW ic; MIDIOUTCAPSW oc;
    REQUIRE(!direct_in(7,MIDM_GETDEVCAPS,0,(Word)&ic,sizeof ic));
    REQUIRE(!direct_out(7,MODM_GETDEVCAPS,0,(Word)&oc,sizeof oc));
    REQUIRE(ic.vDriverVersion==0x0200 && oc.vDriverVersion==0x0200);
    REQUIRE(!wcscmp(ic.szPname,L"AMT8-in:8") && !wcscmp(oc.szPname,L"AMT8-out:8"));
    printf("Direct 2.0.0 %u-bit, physical loopback 8 only\n",(unsigned)sizeof(Word)*8);
}
static DWORD direct_open(BOOL input,void *id,Word cb){
    MIDIOPENDESC desc={.hMidi=(HMIDI)id,.dwCallback=cb};
    return (input?direct_in:direct_out)(7,input?MIDM_OPEN:MODM_OPEN,(Word)id,(Word)&desc,cb?CALLBACK_FUNCTION:0);
}
#define midiInOpen(id,p,cb,u,f) direct_open(TRUE,id,cb)
#define midiOutOpen(id,p,cb,u,f) direct_open(FALSE,id,cb)
#define midiInPrepareHeader(i,h,n) direct_in(7,MIDM_PREPARE,(Word)i,(Word)h,n)
#define midiInAddBuffer(i,h,n) direct_in(7,MIDM_ADDBUFFER,(Word)i,(Word)h,n)
#define midiInStart(i) direct_in(7,MIDM_START,(Word)i,0,0)
#define midiInReset(i) direct_in(7,MIDM_RESET,(Word)i,0,0)
#define midiInUnprepareHeader(i,h,n) direct_in(7,MIDM_UNPREPARE,(Word)i,(Word)h,n)
#define midiInClose(i) direct_in(7,MIDM_CLOSE,(Word)i,0,0)
#define midiOutPrepareHeader(i,h,n) direct_out(7,MODM_PREPARE,(Word)i,(Word)h,n)
#define midiOutUnprepareHeader(i,h,n) direct_out(7,MODM_UNPREPARE,(Word)i,(Word)h,n)
#define midiOutLongMsg(i,h,n) direct_out(7,MODM_LONGDATA,(Word)i,(Word)h,n)
#define midiOutShortMsg(i,d) direct_out(7,MODM_DATA,(Word)i,(Word)(d),0)
#define midiOutClose(i) direct_out(7,MODM_CLOSE,(Word)i,0,0)
