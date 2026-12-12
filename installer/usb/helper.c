// SPDX-License-Identifier: LGPL-3.0-or-later
#define _WIN32_WINNT 0x0A00
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <wincrypt.h>
#include <mssip.h>
#include <mscat.h>
#include <stdio.h>
#include <wchar.h>
#include <strsafe.h>

BOOL MakeCatalog(LPCSTR,LPCSTR,BYTE*,BYTE*);
BOOL SignCatalog(LPCSTR,PCCERT_CONTEXT);
static DWORD failure_code;
static int failure_line;
#define CHECK(x) do{if(!(x)) {failure_code=GetLastError(); failure_line=__LINE__; fwprintf(stderr,L"Failure at %d (0x%lx)\n",failure_line,failure_code); return FALSE;}}while(0)
static const WCHAR *ids[]={L"USB\\VID_086A&PID_0001",L"USB\\VID_086A&PID_0002"};
static int identify(const WCHAR *dev){
    for(int i=0;i<2;i++){
        size_t n=wcslen(ids[i]);
        if(!_wcsnicmp(dev,ids[i],n) && dev[n]==L'\\' && dev[n+1])return i;
    }
    return -1;
}
static BOOL oem(const WCHAR *s){
    if(_wcsnicmp(s,L"oem",3))return FALSE;
    size_t n=wcsspn(s+3,L"0123456789");
    return n && n<=8 && !_wcsicmp(s+3+n,L".inf");
}
typedef struct {
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    WCHAR instance[512],inf[MAX_PATH];
    int model;
} Target;
static BOOL inspect(Target *t){
    t->set=SetupDiGetClassDevsW(NULL,L"USB",NULL,DIGCF_ALLCLASSES|DIGCF_PRESENT);
    CHECK(t->set!=INVALID_HANDLE_VALUE);
    SP_DEVINFO_DATA dev={.cbSize=sizeof dev};
    WCHAR id[512];
    for(DWORD i=0;SetupDiEnumDeviceInfo(t->set,i,&dev);i++){
        CHECK(SetupDiGetDeviceInstanceIdW(t->set,&dev,id,512,NULL));
        int m=identify(id);
        if(m<0)continue;
        CHECK(!t->instance[0]);
        wcscpy(t->instance,id);
        t->dev=dev;t->model=m;
    }
    CHECK(GetLastError()==ERROR_NO_MORE_ITEMS && t->instance[0]);
    WCHAR service[256]={0},hw[1024]={0};
    DWORD type=0;
    CHECK(SetupDiGetDeviceRegistryPropertyW(t->set,&t->dev,SPDRP_HARDWAREID,&type,(BYTE*)hw,sizeof(hw)-4,NULL) && type==REG_MULTI_SZ);
    BOOL match=FALSE;
    for(WCHAR *p=hw;*p;p+=wcslen(p)+1)if(!_wcsicmp(p,ids[t->model]))match=TRUE;
    CHECK(match);
    BOOL svc=SetupDiGetDeviceRegistryPropertyW(t->set,&t->dev,SPDRP_SERVICE,&type,(BYTE*)service,sizeof(service)-2,NULL);
    CHECK(svc ? (type==REG_SZ && _wcsicmp(service,L"WinUSB")) : GetLastError()==ERROR_INVALID_DATA);
    DEVPROPTYPE prop;
    if(SetupDiGetDevicePropertyW(t->set,&t->dev,&DEVPKEY_Device_DriverInfPath,&prop,(BYTE*)t->inf,sizeof(t->inf)-2,NULL,0)){
        CHECK(prop==DEVPROP_TYPE_STRING && oem(t->inf));
    }else{
        ULONG state=0,problem=0;
        CHECK(GetLastError()==ERROR_NOT_FOUND && !svc && CM_Get_DevNode_Status(&state,&problem,t->dev.DevInst,0)==CR_SUCCESS && problem==28);
    }
    return TRUE;
}
static BOOL save(const WCHAR *filename,const void *data,DWORD len){
    DWORD wrote;
    HANDLE file=CreateFileW(filename,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(file!=INVALID_HANDLE_VALUE);
    BOOL ok=WriteFile(file,data,len,&wrote,NULL) && wrote==len && FlushFileBuffers(file);
    CloseHandle(file);return ok;
}
static BOOL package(int model){
    char inf[2000],hwid[64];
    CHECK(model==0 || model==1);
    snprintf(hwid,sizeof hwid,"USB\\VID_086A&PID_000%d",model+1);
    int n=snprintf(inf,sizeof inf,
        "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=USBDevice\r\n"
        "ClassGuid={88BAE032-5A81-49f0-BC3D-A4FF138216D6}\r\nProvider=%%Provider%%\r\n"
        "DriverVer=01/01/2026,1.1.0.0\r\nCatalogFile=amt8.cat\r\nPnpLockdown=1\r\n"
        "[Manufacturer]\r\n%%Provider%%=Devices,NTamd64.10.0...22000\r\n"
        "[Devices.NTamd64.10.0...22000]\r\n%%Device%%=Install,%s\r\n"
        "[Install.NT]\r\nInclude=winusb.inf\r\nNeeds=WINUSB.NT\r\n"
        "[Install.NT.Services]\r\nInclude=winusb.inf\r\nNeeds=WINUSB.NT.Services\r\n"
        "[Install.NT.HW]\r\nAddReg=Interface\r\n[Interface]\r\n"
        "HKR,,DeviceInterfaceGUIDs,0x10000,\"{BCA47083-F82D-42D4-BACC-E92A9C9469D5}\"\r\n"
        "[Strings]\r\nProvider=\"AMT8 Native Community\"\r\nDevice=\"Emagic AMT8 (WinUSB)\"\r\n",hwid);
    CHECK(n>0 && n<(int)sizeof inf && save(L"amt8.inf",inf,n));
    HCATADMIN ctx=NULL;
    CHECK(CryptCATAdminAcquireContext2(&ctx,NULL,L"SHA256",NULL,0));
    HANDLE f=CreateFileW(L"amt8.inf",GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    BYTE hash[32];DWORD size=32;
    CHECK(f!=INVALID_HANDLE_VALUE && CryptCATAdminCalcHashFromFileHandle2(ctx,f,&size,hash,0) && size==32);
    BYTE index[20];size=20;
    CHECK(SetFilePointer(f,0,NULL,FILE_BEGIN)==0 && CryptCATAdminCalcHashFromFileHandle(f,&size,index,0) && size==20);
    CloseHandle(f);CryptCATAdminReleaseContext(ctx,0);
    CHECK(GetFileAttributesW(L"amt8.cat")==INVALID_FILE_ATTRIBUTES && MakeCatalog("amt8.cat",hwid,hash,index));
    HANDLE cat=CryptCATOpen(L"amt8.cat",CRYPTCAT_OPEN_EXISTING,0,0,0);
    CHECK(cat!=INVALID_HANDLE_VALUE);
    WCHAR tag[65],shortTag[41];
    for(int i=0;i<32;i++)swprintf(tag+i*2,3,L"%02X",hash[i]);
    for(int i=0;i<20;i++)swprintf(shortTag+i*2,3,L"%02X",index[i]);
    CHECK(CryptCATGetMemberInfo(cat,shortTag));
    CRYPTCATMEMBER *entry=CryptCATGetMemberInfo(cat,tag);
    CHECK(entry && entry->pIndirectData && entry->pIndirectData->Digest.cbData==32 &&
          !memcmp(entry->pIndirectData->Digest.pbData,hash,32));
    CryptCATClose(cat);
    return TRUE;
}

// Only a successful export permits replacing an existing OEM package.
static BOOL backup(Target *t){
    WCHAR line[1024],sys[MAX_PATH],tool[MAX_PATH];
    CHECK(SUCCEEDED(StringCchPrintfW(line,1024,L"\xfeff%s\r\nPrevious INF: %s\r\n",t->instance,t->inf[0]?t->inf:L"none")));
    CHECK(save(L"previous.txt",line,(DWORD)wcslen(line)*2));
    if(!t->inf[0])return TRUE;
    CHECK(CreateDirectoryW(L"previous",NULL));
    UINT len=GetSystemDirectoryW(sys,MAX_PATH);
    CHECK(len && len<MAX_PATH && SUCCEEDED(StringCchPrintfW(tool,MAX_PATH,L"%s\\pnputil.exe",sys)));
    CHECK(SUCCEEDED(StringCchPrintfW(line,1024,L"\"%s\" /export-driver %s previous",tool,t->inf)));
    PROCESS_INFORMATION pi={0};STARTUPINFOW si={.cb=sizeof si};
    CHECK(CreateProcessW(tool,line,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi));
    DWORD code=1;
    BOOL success=WaitForSingleObject(pi.hProcess,INFINITE)==WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess,&code) && !code;
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    CHECK(success);
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(L"previous\\*",&data);
    CHECK(find!=INVALID_HANDLE_VALUE);
    BOOL found=FALSE;
    do{
        if(data.cFileName[0]==L'.')continue;
        WCHAR pattern[512];
        if(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){
            if(FAILED(StringCchPrintfW(pattern,512,L"previous\\%s\\*.inf",data.cFileName)))continue;
        }else wcscpy(pattern,L"previous\\*.inf");
        WIN32_FIND_DATAW file;
        HANDLE sub=FindFirstFileW(pattern,&file);
        if(sub!=INVALID_HANDLE_VALUE){found=file.nFileSizeLow>0;FindClose(sub);}
    }while(!found && FindNextFileW(find,&data));
    FindClose(find);return found;
}
// A fresh non-exportable key signs one catalog. Delete it before trusting the public certificate.
#ifdef OFFLINE_SIGN_TEST
#define KEY_SCOPE 0
#else
#define KEY_SCOPE CRYPT_MACHINE_KEYSET
#endif
static PCCERT_CONTEXT sign_once(WCHAR *key){
    HCRYPTPROV prov=0;HCRYPTKEY pair=0;
    if(!CryptAcquireContextW(&prov,key,MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,
        KEY_SCOPE|CRYPT_NEWKEYSET|CRYPT_SILENT))return NULL;
    BYTE name[512],eku[128];DWORD bytes=sizeof name,sz=sizeof eku;
    WCHAR cn[128];StringCchPrintfW(cn,128,L"CN=AMT8 Native local %s",key);
    CERT_NAME_BLOB subject={0,name};
    LPSTR usage=szOID_PKIX_KP_CODE_SIGNING;
    CERT_ENHKEY_USAGE uses={1,&usage};
    CRYPT_KEY_PROV_INFO info={key,MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,KEY_SCOPE,0,NULL,AT_SIGNATURE};
    CRYPT_ALGORITHM_IDENTIFIER algorithm={szOID_RSA_SHA256RSA,{0,NULL}};
    PCCERT_CONTEXT pub=NULL;
    if(CryptGenKey(prov,AT_SIGNATURE,3072U<<16,&pair) &&
       CertStrToNameW(X509_ASN_ENCODING,cn,CERT_X500_NAME_STR,NULL,name,&bytes,NULL) &&
       CryptEncodeObject(X509_ASN_ENCODING,X509_ENHANCED_KEY_USAGE,&uses,eku,&sz)){
        subject.cbData=bytes;
        CERT_EXTENSION ext={szOID_ENHANCED_KEY_USAGE,FALSE,{sz,eku}};
        CERT_EXTENSIONS extensions={1,&ext};
        PCCERT_CONTEXT cert=CertCreateSelfSignCertificate(prov,&subject,0,&info,&algorithm,NULL,NULL,&extensions);
        if(cert){
            if(SignCatalog("amt8.cat",cert))pub=CertCreateCertificateContext(X509_ASN_ENCODING,cert->pbCertEncoded,cert->cbCertEncoded);
            CertFreeCertificateContext(cert);
        }
    }
    if(pair)CryptDestroyKey(pair);
    CryptReleaseContext(prov,0);
    if(!CryptAcquireContextW(&prov,key,MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,KEY_SCOPE|CRYPT_DELETEKEYSET|CRYPT_SILENT)){
        if(pub)CertFreeCertificateContext(pub);
        return NULL;
    }
    return pub;
}
static BOOL bind_one(Target *t,BOOL *restart){
    WCHAR path[MAX_PATH],published[MAX_PATH];DWORD len=GetFullPathNameW(L"amt8.inf",MAX_PATH,path,NULL);
    CHECK(len && len<MAX_PATH);
    CHECK(SetupCopyOEMInfW(path,NULL,SPOST_PATH,0,published,MAX_PATH,NULL,NULL));
    CHECK(save(L"published.txt",published,(DWORD)wcslen(published)*2));
    SP_DEVINSTALL_PARAMS_W params={.cbSize=sizeof params};
    CHECK(SetupDiGetDeviceInstallParamsW(t->set,&t->dev,&params));
    params.Flags|=DI_ENUMSINGLEINF|DI_QUIETINSTALL;
    CHECK(SUCCEEDED(StringCchCopyW(params.DriverPath,MAX_PATH,published)));
    CHECK(SetupDiSetDeviceInstallParamsW(t->set,&t->dev,&params));
    CHECK(SetupDiBuildDriverInfoList(t->set,&t->dev,SPDIT_COMPATDRIVER));
    SP_DRVINFO_DATA_W drv={.cbSize=sizeof drv};
    CHECK(SetupDiEnumDriverInfoW(t->set,&t->dev,SPDIT_COMPATDRIVER,0,&drv));
    BYTE buf[4096];SP_DRVINFO_DETAIL_DATA_W *detail=(void*)buf;
    detail->cbSize=sizeof *detail;
    CHECK(SetupDiGetDriverInfoDetailW(t->set,&t->dev,&drv,detail,sizeof buf,NULL));
    CHECK(!_wcsicmp(detail->InfFileName,published) && !_wcsicmp(detail->HardwareID,ids[t->model]));
    CHECK(DiInstallDevice(NULL,t->set,&t->dev,&drv,0,restart));
    return TRUE;
}
#ifdef OFFLINE_SIGN_TEST
static HCERTSTORE simulated[2];
static int failAt;
#endif
static int temporary_trust(PCCERT_CONTEXT pub,Target *t){
    const WCHAR *names[]={L"Root",L"TrustedPublisher"};
    HCERTSTORE stores[2]={0};PCCERT_CONTEXT added[2]={0};
    BOOL restart=FALSE,clean=TRUE;int result=35;
    for(int i=0;i<2;i++){
#ifdef OFFLINE_SIGN_TEST
        stores[i]=(i==failAt)?NULL:CertDuplicateStore(simulated[i]);
#else
        stores[i]=CertOpenStore(CERT_STORE_PROV_SYSTEM_W,0,0,CERT_SYSTEM_STORE_LOCAL_MACHINE|CERT_STORE_OPEN_EXISTING_FLAG,names[i]);
#endif
        if(!stores[i] || !CertAddCertificateContextToStore(stores[i],pub,CERT_STORE_ADD_NEW,&added[i]))goto cleanup;
    }
#ifdef OFFLINE_SIGN_TEST
    result=failAt==2?36:0;
#else
    result=bind_one(t,&restart)?(restart?37:0):36;
#endif
cleanup:
    for(int i=1;i>=0;i--){
        if(added[i] && !CertDeleteCertificateFromStore(added[i]))clean=FALSE;
        if(stores[i]){
            PCCERT_CONTEXT remaining=CertFindCertificateInStore(stores[i],X509_ASN_ENCODING,0,CERT_FIND_EXISTING,pub,NULL);
            if(remaining){CertFreeCertificateContext(remaining);clean=FALSE;}
            else if(GetLastError()!=(DWORD)CRYPT_E_NOT_FOUND)clean=FALSE;
            CertCloseStore(stores[i],0);
        }
    }
    return clean?result:38;
}

static int install(void){
    Target a={0},b={0};
    if(!IsUserAnAdmin() || !inspect(&a))return 30;
    WCHAR question[1800],dir[MAX_PATH],key[40];GUID guid;PWSTR base=NULL;
    if(FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(&guid,key,40) ||
       FAILED(SHGetKnownFolderPath(&FOLDERID_ProgramFiles,0,NULL,&base)) ||
       FAILED(StringCchPrintfW(dir,MAX_PATH,L"%s\\AMT8-USB-Recovery-%s",base,key)))return 31;
    CoTaskMemFree(base);
    if(FAILED(StringCchPrintfW(question,1800,
       L"Confirm that this device is physically labelled Emagic AMT8. Other Emagic units can share an ID.\n\n%s\nCurrent package: %s\n\n"
       L"Set up Microsoft WinUSB on this unit? This can stop other software working. Windows may reuse the package for devices with this ID.\n\n"
       L"Setup will back up the current OEM package if present, sign a new catalog locally, delete its private key, and temporarily trust its certificate in Local Machine Root and Trusted Publishers. An interruption can leave trust entries behind.\n\n"
       L"Recovery files will remain in\n%s\n\nOnly continue if you accept these changes.",a.instance,a.inf[0]?a.inf:L"none",dir)))return 31;
    if(MessageBoxW(NULL,question,L"Experimental AMT8 USB setup",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2|MB_SETFOREGROUND)!=IDYES)return 32;
    if(!CreateDirectoryW(dir,NULL) || !SetCurrentDirectoryW(dir) || !backup(&a))return 33;
    if(!package(a.model))return 34;
    PCCERT_CONTEXT pub=sign_once(key);
    if(!pub || !save(L"local.cer",pub->pbCertEncoded,pub->cbCertEncoded))return 34;
    if(!inspect(&b) || _wcsicmp(a.instance,b.instance) || _wcsicmp(a.inf,b.inf))return 30;
    int result=temporary_trust(pub,&b);
    if(result==36 || result==38){
        char msg[200];
        int n=snprintf(msg,sizeof msg,"AMT8 USB helper result %d, helper.c line %d, Windows last error 0x%08lx\r\n",result,failure_line,failure_code);
        if(n>0 && n<(int)sizeof msg)save(L"binding-error.txt",msg,(DWORD)n);
    }
    CertFreeCertificateContext(pub);
    SetupDiDestroyDeviceInfoList(a.set);SetupDiDestroyDeviceInfoList(b.set);
    return result;
}
int main(int argc,char **argv){
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || argc!=2)return 1;
    #ifdef OFFLINE_SIGN_TEST
    if(!strcmp(argv[1],"sign-test")){
        WCHAR key[40];GUID guid;
        if(FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(&guid,key,40) || !package(0))return 4;
        PCCERT_CONTEXT cert=sign_once(key);
        if(!cert)return 5;
        for(int i=0;i<2;i++){
            simulated[i]=CertOpenStore(CERT_STORE_PROV_MEMORY,0,0,0,NULL);
            if(!simulated[i])return 8;
        }
        for(failAt=0;failAt<4;failAt++){
            int expected=failAt<2?35:(failAt==2?36:0);
            if(temporary_trust(cert,NULL)!=expected)return 9;
            for(int i=0;i<2;i++)if(CertEnumCertificatesInStore(simulated[i],NULL))return 10;
        }
        for(int i=0;i<2;i++)CertCloseStore(simulated[i],0);
        CertFreeCertificateContext(cert);
        HCRYPTPROV p=0;
        if(CryptAcquireContextW(&p,key,MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,CRYPT_SILENT))return 6;
        return GetLastError()==(DWORD)NTE_BAD_KEYSET?0:7;
    }
#else
    if(!strcmp(argv[1],"install"))return install();
#endif
    if(!strcmp(argv[1],"test")){
        if(identify(L"USB\\VID_086A&PID_0001\\x")!=0 || identify(L"usb\\vid_086a&pid_0002\\x")!=1 ||
           identify(L"USB\\VID_086A&PID_0001&MI_00\\x")>=0 || identify(L"USB\\VID_086A&PID_0003\\x")>=0 ||
           identify(L"USB\\VID_086A&PID_0001")>=0 || !oem(L"oem37.inf") || oem(L"oem.inf") ||
           oem(L"oem2.inf /other") || oem(L"winusb.inf"))return 2;
        return 0;
    }
    if(!strcmp(argv[1],"sample1"))return package(0)?0:3;
    if(!strcmp(argv[1],"sample2"))return package(1)?0:3;
    return 1;
}


