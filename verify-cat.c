// SPDX-License-Identifier: Apache-2.0
#define _WIN32_WINNT 0x0a00

#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#include <mscat.h>
#include <setupapi.h>
#include <stdio.h>
int wmain(int argc,WCHAR** argv){
 if(argc!=3)return 1;
 WCHAR inf[MAX_PATH],cat[MAX_PATH],tag[65];
 if(!GetFullPathNameW(argv[1],MAX_PATH,inf,NULL)||!GetFullPathNameW(argv[2],MAX_PATH,cat,NULL))return 2;
 HCATADMIN admin=NULL;BYTE hash[32];DWORD size=32;
 HANDLE file=CreateFileW(inf,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
 if(file==INVALID_HANDLE_VALUE||!CryptCATAdminAcquireContext2(&admin,NULL,L"SHA256",NULL,0)||
    !CryptCATAdminCalcHashFromFileHandle2(admin,file,&size,hash,0)||size!=32)return 3;
 for(int i=0;i<32;i++)swprintf(tag+i*2,3,L"%02X",hash[i]);
 HANDLE catalog=CryptCATOpen(cat,CRYPTCAT_OPEN_EXISTING,0,0,0);
 if(catalog==INVALID_HANDLE_VALUE)return 4;
 BOOL found=CryptCATGetMemberInfo(catalog,tag)!=NULL;
 printf("member=%d ",found);
 CryptCATClose(catalog);
 WINTRUST_CATALOG_INFO ci={.cbStruct=sizeof ci,.pcwszCatalogFilePath=cat,.pcwszMemberTag=tag,.pcwszMemberFilePath=inf,.hMemberFile=file,.hCatAdmin=admin};
 WINTRUST_DATA wd={.cbStruct=sizeof wd,.dwUIChoice=WTD_UI_NONE,.fdwRevocationChecks=WTD_REVOKE_NONE,.dwUnionChoice=WTD_CHOICE_CATALOG,.pCatalog=&ci,.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL};
 GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
 LONG r=WinVerifyTrust(NULL,&action,&wd);
 printf("WinVerifyTrust=%08lx ",r);
 CloseHandle(file);CryptCATAdminReleaseContext(admin,0);
 SP_INF_SIGNER_INFO_W si={.cbSize=sizeof si};
 BOOL valid=SetupVerifyInfFileW(inf,NULL,&si);
 printf("SetupVerifyInfFile=%08lx\n",valid?0:GetLastError());
 return found && (r==0||r==CERT_E_UNTRUSTEDROOT)?0:5;
}
