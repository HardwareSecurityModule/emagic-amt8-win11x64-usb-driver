// SPDX-License-Identifier: LGPL-3.0-or-later
// Compare every byte, including the catalog. Refuse links, extra entries,
// incomplete enumeration and unrepresentable paths.
static BOOL regular_dir(PCWSTR path){
    DWORD flags=GetFileAttributesW(path);
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_DIRECTORY) &&
           !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
}
static BOOL identical(PCWSTR source,PCWSTR dest){
    HANDLE a=CreateFileW(source,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(a==INVALID_HANDLE_VALUE)return FALSE;
    HANDLE b=CreateFileW(dest,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    BOOL match=FALSE;
    if(b!=INVALID_HANDLE_VALUE){
        BYTE x[16384],y[16384];
        DWORD nx,ny;
        while(ReadFile(a,x,sizeof x,&nx,NULL) && ReadFile(b,y,sizeof y,&ny,NULL)){
            if(nx!=ny || memcmp(x,y,nx))break;
            if(!nx){match=TRUE;break;}
        }
        CloseHandle(b);
    }
    CloseHandle(a);
    return match;
}
static BOOL inventory(PCWSTR src,PCWSTR dst,unsigned depth,BOOL compare,BOOL *catalog){
    WCHAR pattern[512],a[512],b[512];
    if(depth>32 || !regular_dir(src) || !regular_dir(dst) ||
       FAILED(StringCchPrintfW(pattern,512,L"%s\\*",src)))return FALSE;
    WIN32_FIND_DATAW data;
    HANDLE find=FindFirstFileW(pattern,&data);
    if(find==INVALID_HANDLE_VALUE)return FALSE;
    BOOL ok=FALSE;
    do{
        PCWSTR name=data.cFileName;
        if(!wcscmp(name,L".") || !wcscmp(name,L".."))continue;
        if(FAILED(StringCchPrintfW(a,512,L"%s\\%s",src,name)) ||
           FAILED(StringCchPrintfW(b,512,L"%s\\%s",dst,name)))goto done;
        DWORD flags=GetFileAttributesW(b);
        if(flags==INVALID_FILE_ATTRIBUTES || ((flags|data.dwFileAttributes)&FILE_ATTRIBUTE_REPARSE_POINT)
           || ((flags^data.dwFileAttributes)&FILE_ATTRIBUTE_DIRECTORY))goto done;
        if(flags&FILE_ATTRIBUTE_DIRECTORY){
            if(!inventory(a,b,depth+1,compare,catalog))goto done;
        }else if(compare){
            if(!identical(a,b))goto done;
            PCWSTR ext=wcsrchr(name,L'.');
            if(ext && !_wcsicmp(ext,L".cat") && (data.nFileSizeHigh || data.nFileSizeLow))*catalog=TRUE;
        }
    }while(FindNextFileW(find,&data));
    ok=GetLastError()==ERROR_NO_MORE_FILES;
done:
    FindClose(find);
    return ok;
}
static BOOL verified_tree(PCWSTR src,PCWSTR dst,PCWSTR inf){
    BOOL catalog=FALSE;
    WCHAR path[512];
    WIN32_FILE_ATTRIBUTE_DATA attr;
    return SUCCEEDED(StringCchPrintfW(path,512,L"%s\\%s",src,inf)) &&
        GetFileAttributesExW(path,GetFileExInfoStandard,&attr) &&
        !(attr.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && (attr.nFileSizeLow || attr.nFileSizeHigh) &&
        inventory(src,dst,0,TRUE,&catalog) && catalog && inventory(dst,src,0,FALSE,&catalog);
}
// Some MinGW headers omit this Windows SetupAPI declaration.
WINSETUPAPI BOOL WINAPI SetupGetInfDriverStoreLocationW(PCWSTR,PSP_ALTPLATFORM_INFO,PCWSTR,PWSTR,DWORD,PDWORD);
static BOOL verified_export(PCWSTR published,PCWSTR dest){
    WCHAR store[512],win[MAX_PATH],path[512];
    UINT n=GetWindowsDirectoryW(win,MAX_PATH);
    if(!n || n>=MAX_PATH || !oem(published) ||
       FAILED(StringCchPrintfW(path,512,L"%s\\INF\\%s",win,published)) ||
       !SetupGetInfDriverStoreLocationW(path,NULL,NULL,store,512,NULL) || !identical(path,store)){fwprintf(stderr,L"Store lookup or INF comparison failed %lu\n",GetLastError());return FALSE;}
    WCHAR *inf=wcsrchr(store,L'\\');
    if(!inf)return FALSE;
    *inf++=0;
    BOOL ok=verified_tree(store,dest,inf);
    if(!ok)fwprintf(stderr,L"Inventory mismatch %ls %ls %lu\n",store,inf,GetLastError());
    return ok;
}
