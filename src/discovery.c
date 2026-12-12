// SPDX-License-Identifier: Apache-2.0
#include "discovery.h"
#include <setupapi.h>
#include <objbase.h>
#include <wchar.h>

// Look up the interface on this specific devnode. No USB transfers or driver changes.
static BOOL interface_path(HDEVINFO set, SP_DEVINFO_DATA *device, const GUID *guid, WCHAR *path){
    SP_DEVICE_INTERFACE_DATA id={.cbSize=sizeof id};
    BYTE detail[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)+AMT_PATH*sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W d=(void*)detail;
    d->cbSize=sizeof(*d);
    WCHAR instance[512];
    if(!SetupDiGetDeviceInstanceIdW(set,device,instance,512,NULL)) return FALSE;
    HDEVINFO interfaces=SetupDiGetClassDevsW(guid,instance,NULL,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(interfaces==INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok=SetupDiEnumDeviceInterfaces(interfaces,NULL,guid,0,&id) &&
            SetupDiGetDeviceInterfaceDetailW(interfaces,&id,d,sizeof detail,NULL,NULL) &&
            wcslen(d->DevicePath)<AMT_PATH;
    if(ok) wcscpy(path,d->DevicePath);
    SetupDiDestroyDeviceInfoList(interfaces);
    return ok;
}
static BOOL resolve_interface(HDEVINFO set,SP_DEVINFO_DATA *device,WCHAR *path){
    static const GUID original={0xc0a15e1e,0x5fe3,0x4e6b,{0x9d,0x4d,0x87,0x2a,0x63,0xd4,0xf6,0xc2}};
    HKEY key=SetupDiOpenDevRegKey(set,device,DICS_FLAG_GLOBAL,0,DIREG_DEV,KEY_QUERY_VALUE);
    if(key!=INVALID_HANDLE_VALUE){
        BOOL found=FALSE;
        for(int pass=0;pass<2 && !found;pass++){
            WCHAR values[1024]={0};
            DWORD size=sizeof values-2*sizeof(WCHAR);
            if(RegGetValueW(key,NULL,pass?L"DeviceInterfaceGUID":L"DeviceInterfaceGUIDs",
                            RRF_RT_REG_MULTI_SZ|RRF_RT_REG_SZ,NULL,values,&size)!=ERROR_SUCCESS) continue;
            for(WCHAR *v=values;*v;v+=wcslen(v)+1){
                GUID guid;
                if(wcslen(v)==38 && v[0]=='{' && CLSIDFromString(v,&guid)==S_OK &&
                   interface_path(set,device,&guid,path)){found=TRUE;break;}
            }
        }
        RegCloseKey(key);
        if(found) return TRUE;
    }
    return interface_path(set,device,&original,path);
}
int discover_amt(WCHAR *path){
    HDEVINFO set=SetupDiGetClassDevsW(NULL,L"USB",NULL,DIGCF_PRESENT|DIGCF_ALLCLASSES);
    if(set==INVALID_HANDLE_VALUE) return 14;
    SP_DEVINFO_DATA device={.cbSize=sizeof device};
    int result=10;
    for(DWORD i=0;SetupDiEnumDeviceInfo(set,i,&device);i++){
        WCHAR id[512],service[128]={0};
        if(!SetupDiGetDeviceInstanceIdW(set,&device,id,512,NULL)) continue;
        if(_wcsnicmp(id,L"USB\\VID_086A&PID_0001\\",22) &&
           _wcsnicmp(id,L"USB\\VID_086A&PID_0002\\",22)) continue;
        if(result!=10){result=11;break;}
        if(!SetupDiGetDeviceRegistryPropertyW(set,&device,SPDRP_SERVICE,NULL,(BYTE*)service,
                                               sizeof service-sizeof(WCHAR),NULL) || _wcsicmp(service,L"WinUSB")){
            result=12;continue;
        }
        result=resolve_interface(set,&device,path) ? 0 : 13;
    }
    SetupDiDestroyDeviceInfoList(set);
    return result;
}
#ifdef DEVICE_CHECK
#include <stdio.h>
int main(void){
    WCHAR path[AMT_PATH];
    int rc=discover_amt(path);
    switch(rc){
    case 0: puts("Ready: one AMT8 with a WinUSB interface.");break;
    case 10: puts("Connect and power on one AMT8.");break;
    case 11: puts("More than one matching interface is connected.");break;
    case 12: puts("The AMT8 is not using WinUSB.");break;
    case 13: puts("No active WinUSB device interface found.");break;
    default: puts("Windows USB enumeration failed.");
    }
    return rc;
}
#endif
