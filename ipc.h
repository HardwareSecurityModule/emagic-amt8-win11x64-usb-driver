// SPDX-License-Identifier: Apache-2.0
// Session-local, logon-specific, non-inheritable objects. Trust peers within a logon.
#include <sddl.h>
#include <aclapi.h>
static BOOL create_bus(void){
    HANDLE token=NULL;
    TOKEN_STATISTICS stats;
    DWORD n=0;
    BYTE userbuf[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE];
    PTOKEN_USER user=(PTOKEN_USER)userbuf;
    LPWSTR sid=NULL;
    WCHAR acl[320],prefix[128],name[192];
    SECURITY_ATTRIBUTES sa={.nLength=sizeof sa};
    BOOL ok=FALSE;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return FALSE;
    if(!GetTokenInformation(token,TokenUser,userbuf,sizeof userbuf,&n) ||
       !GetTokenInformation(token,TokenStatistics,&stats,sizeof stats,&n) ||
       !ConvertSidToStringSidW(user->User.Sid,&sid)) goto done;
    if(swprintf(acl,320,L"O:%lsD:P(A;;GA;;;%ls)",sid,sid)<0 ||
       !ConvertStringSecurityDescriptorToSecurityDescriptorW(acl,SDDL_REVISION_1,&sa.lpSecurityDescriptor,NULL)) goto done;
    if(swprintf(prefix,128,L"%ls%08lx%08lx.",PREFIX,(DWORD)stats.AuthenticationId.HighPart,stats.AuthenticationId.LowPart)<0) goto done;
    for(unsigned i=0;i<14+2*READERS;i++){
        HANDLE h;
        if(swprintf(name,192,L"%ls%u",prefix,i)<0) goto done;
        if(i==0) h=map=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Bus),name);
        else if(i==1) h=guard=CreateMutexW(&sa,FALSE,name);
        else if(i==2) h=leader=CreateMutexW(&sa,FALSE,name);
        else if(i==3) h=writer=CreateMutexW(&sa,FALSE,name);
        else if(i==4) h=kick=CreateEventW(&sa,FALSE,FALSE,name);
        else if(i==5) h=reply=CreateEventW(&sa,FALSE,FALSE,name);
        else if(i<14) h=ports[i-6]=CreateMutexW(&sa,FALSE,name);
        else if(i<14+READERS) h=wake[i-14]=CreateEventW(&sa,FALSE,FALSE,name);
        else h=lease[i-14-READERS]=CreateMutexW(&sa,FALSE,name);
        if(!h) goto done;
        PSECURITY_DESCRIPTOR sd=NULL;
        PSID owner=NULL;
        if(GetSecurityInfo(h,SE_KERNEL_OBJECT,OWNER_SECURITY_INFORMATION,
                           &owner,NULL,NULL,NULL,&sd)!=ERROR_SUCCESS) goto done;
        BOOL same=owner && EqualSid(owner,user->User.Sid);
        LocalFree(sd);
        if(!same) goto done;
    }
    ok=TRUE;
done:
    if(sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
    if(sid) LocalFree(sid);
    CloseHandle(token);
    return ok;
}

