// SPDX-License-Identifier: Apache-2.0
#include "amt.h"
#include <setupapi.h>
#include <usb.h>
#include <winusb.h>

// Identical on i686 and x64. No application pointers in shared memory.
enum { RING=65536, READERS=16 };
typedef struct { DWORD stamp; BYTE port,byte,pad[2]; } Item;
typedef struct {
    LONG online;
    DWORD written,epoch,request,completed,ok,len;
    BYTE bytes[32];
    DWORD listeners,last[8],credit[8],clockAt[8],period[8]; Item rx[RING];
} Bus;
_Static_assert(sizeof(Bus)==524480,"shared ABI");
#ifdef SIMULATE
#define PREFIX L"Local\\AmtNative.Sim.v32."
#else
#define PREFIX L"Local\\AmtNative.086A.v32."
#endif
static Bus *bus;
static HANDLE wake[READERS],lease[READERS],ports[8],map,guard,leader,writer,kick,reply,quit,ownerThread,readerThread;
static DWORD cursor,epoch;
static BOOL lock(HANDLE h,DWORD ms){
    DWORD r=WaitForSingleObject(h,ms);
    return r==WAIT_OBJECT_0 || r==WAIT_ABANDONED;
}
static BYTE route;
static BOOL selecting;
// Startup traffic is discarded, but the persistent input selection must survive it.
static void ingest(const BYTE *data,DWORD len,BOOL deliver){
    DWORD stamp=monotonic_ms();
    if(!lock(guard,1000)) return;
    DWORD prior=bus->written;
    for(DWORD i=0;i<len;i++){
        BYTE b=data[i];
        if(b==0xff) break;
        if(selecting){
            route=b<=8 ? b : 0;
            selecting=FALSE;
        }else if(b==0xf5) selecting=TRUE;
        else if(deliver && route) bus->rx[bus->written++ % RING]=(Item){stamp,route-1,b,{0,0}};
    }
    DWORD notify=bus->written!=prior ? bus->listeners : 0;
    ReleaseMutex(guard);
    for(unsigned i=0;i<READERS;i++) if(notify & (1u<<i)) SetEvent(wake[i]);
}

#ifndef SIMULATE
#include "discovery.h"
static HANDLE usb=INVALID_HANDLE_VALUE;
static WINUSB_INTERFACE_HANDLE root,io;
static HANDLE inputEvent;
enum { DEPTH=4 };
typedef struct { OVERLAPPED op; BYTE packet[32]; BOOL pending; } ReadSlot;
static ReadSlot queue[DEPTH];
static unsigned nextRead;

static BOOL write_usb(BYTE *bytes,DWORD n){
    ULONG actual=0;
    return WinUsb_WritePipe(io,2,bytes,n,&actual,NULL) && actual==n;
}
static BOOL submit(ReadSlot *slot){
    HANDLE event=slot->op.hEvent;
    ZeroMemory(&slot->op,sizeof slot->op);
    slot->op.hEvent=event;
    ResetEvent(event);
    slot->pending=WinUsb_ReadPipe(io,0x81,slot->packet,sizeof slot->packet,NULL,&slot->op)
                   || GetLastError()==ERROR_IO_PENDING;
    return slot->pending;
}
static BOOL begin_reads(void){
    nextRead=0;
    for(unsigned i=0;i<DEPTH;i++){
        queue[i].op.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
        if(!queue[i].op.hEvent || !submit(&queue[i])) return FALSE;
    }
    inputEvent=queue[0].op.hEvent;
    return TRUE;
}
// Always retire and replenish requests in submission order.
static BOOL finish_read(BOOL deliver){
    ReadSlot *slot=queue+nextRead;
    ULONG n=0;
    BOOL ok=WinUsb_GetOverlappedResult(io,&slot->op,&n,TRUE);
    slot->pending=FALSE;
    if(!ok || n>sizeof slot->packet) return FALSE;
    if(n) ingest(slot->packet,n,deliver);
    if(!submit(slot)) return FALSE;
    nextRead=(nextRead+1)%DEPTH;
    inputEvent=queue[nextRead].op.hEvent;
    return TRUE;
}
static void end_reads(void){
    for(unsigned i=0;i<DEPTH;i++) if(queue[i].pending) CancelIoEx(usb,&queue[i].op);
    for(unsigned i=0;i<DEPTH;i++){
        ULONG n;
        if(queue[i].pending) WinUsb_GetOverlappedResult(io,&queue[i].op,&n,TRUE);
        if(queue[i].op.hEvent) CloseHandle(queue[i].op.hEvent);
    }
    ZeroMemory(queue,sizeof queue);
}

static BOOL drain(DWORD ms){
    ULONGLONG until=GetTickCount64()+ms;
    for(;;){
        ULONGLONG now=GetTickCount64();
        if(now>=until) return TRUE;
        DWORD r=WaitForSingleObject(inputEvent,(DWORD)(until-now));
        if(r==WAIT_TIMEOUT) return TRUE;
        if(r!=WAIT_OBJECT_0 || !finish_read(FALSE)) return FALSE;
    }
}
static BOOL attach(void){
    WCHAR path[AMT_PATH];
    if(discover_amt(path)) return FALSE;
    usb=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                    NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);
    if(usb==INVALID_HANDLE_VALUE || !WinUsb_Initialize(usb,&root) ||
       !WinUsb_GetAssociatedInterface(root,1,&io)) return FALSE;
    UCHAR alt=0;
    if(!WinUsb_GetCurrentAlternateSetting(io,&alt) || (alt && !WinUsb_SetCurrentAlternateSetting(io,0))) return FALSE;
    ULONG timeout=750;
    if(!WinUsb_SetPipePolicy(io,2,PIPE_TRANSFER_TIMEOUT,sizeof timeout,&timeout)) return FALSE;
    if(!begin_reads() || !drain(200)) return FALSE;
    BYTE init[]={0xf0,0,0x20,0x31,0x64,0xb,0,0,0xf7,0xff};
    for(int i=0;i<3;i++) if(!write_usb(init,sizeof init) || !drain(i==2 ? 220 : 80)) return FALSE;
    return TRUE;
}
static void detach(BOOL shutdown){
    if(io && shutdown){
        BYTE off[]={0xf0,0,0x20,0x31,0x64,0x10,0,0x7f,0x40,0xf7,0xff};
        write_usb(off,sizeof off);
    }
    end_reads();
    if(io) WinUsb_Free(io);
    if(root) WinUsb_Free(root);
    if(usb!=INVALID_HANDLE_VALUE) CloseHandle(usb);
    inputEvent=NULL; io=root=NULL; usb=INVALID_HANDLE_VALUE;
}
#else
static HANDLE inputEvent;
static BOOL attach(void){ return (inputEvent=CreateEventW(NULL,TRUE,FALSE,NULL))!=NULL; }
static void detach(BOOL shutdown){ (void)shutdown; if(inputEvent) CloseHandle(inputEvent); inputEvent=NULL; }
static BOOL finish_read(BOOL deliver){ (void)deliver; return FALSE; }
static BOOL write_usb(BYTE *data,DWORD n){ ingest(data,n,TRUE); return TRUE; }
#endif


static BOOL service_tx(void){
    BYTE local[32];
    if(!lock(guard,500)) return FALSE;
    DWORD n=bus->len,ticket=bus->request;
    if(ticket==bus->completed || !n || n>32){ ReleaseMutex(guard); return TRUE; }
    memcpy(local,bus->bytes,n);
    ReleaseMutex(guard);
    BOOL ok=write_usb(local,n);
    if(!lock(guard,500)) return FALSE;
    bus->ok=ok; bus->completed=ticket;
    ReleaseMutex(guard);
    SetEvent(reply);
    return ok;
}
static DWORD WINAPI own(void *unused){
    (void)unused;
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    HANDLE wait[]={quit,leader};
    for(;;){
        DWORD chosen=WaitForMultipleObjects(2,wait,FALSE,INFINITE);
        if(chosen!=WAIT_OBJECT_0+1 && chosen!=WAIT_ABANDONED_0+1) break;
        InterlockedExchange(&bus->online,0);
        route=1; selecting=FALSE;
        BOOL connected=attach();
        if(connected){
            if(!lock(guard,500)){detach(TRUE);ReleaseMutex(leader);break;}
            bus->epoch++;
            ReleaseMutex(guard);
            InterlockedExchange(&bus->online,1);
            HANDLE ev[]={quit,kick,inputEvent};
            for(;;){
                ev[2]=inputEvent;
                DWORD r=WaitForMultipleObjects(3,ev,FALSE,INFINITE);
                if(r==WAIT_OBJECT_0+1){
                    if(!service_tx()) break;
                    if(WaitForSingleObject(inputEvent,0)==WAIT_OBJECT_0 && !finish_read(TRUE)) break;
                }
                else if(r==WAIT_OBJECT_0+2){ if(!finish_read(TRUE)) break; }
                else break;
            }
        }
        InterlockedExchange(&bus->online,0);
        detach(connected);
        ReleaseMutex(leader);
        if(WaitForSingleObject(quit,500)!=WAIT_TIMEOUT) break;
    }
    return 0;
}
static DWORD WINAPI listen_rx(void *unused){
    (void)unused;
    // Each process owns one auto-reset event. A mutex lease is reclaimed
    // by Windows after process exit. Excess clients use timed polling.
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_ABOVE_NORMAL);
    unsigned slot=0;
    while(slot<READERS && !lock(lease[slot],0)) slot++;
    HANDLE events[]={quit,slot<READERS ? wake[slot] : NULL};
    if(slot<READERS) InterlockedOr((volatile LONG*)&bus->listeners,1L<<slot);
    Item copy[512]; DWORD delay=0;
    for(;;){
        DWORD status=WaitForMultipleObjects(slot<READERS ? 2 : 1,events,FALSE,delay);
        if(status==WAIT_OBJECT_0 || status==WAIT_FAILED) break;
        if(!lock(guard,500)) continue;
        DWORD n=bus->written-cursor;
        BOOL lost=n>RING || epoch!=bus->epoch;
        if(n>RING){ cursor=bus->written; n=0; }
        epoch=bus->epoch;
        delay=n>512 ? 0 : (slot<READERS ? 250 : 1);
        if(n>512) n=512;
        for(DWORD i=0;i<n;i++) copy[i]=bus->rx[cursor++ % RING];
        ReleaseMutex(guard);
        if(lost) discontinuity();
        for(DWORD i=0;i<n;i++) if(copy[i].port<8) receive(copy[i].port,copy[i].byte,copy[i].stamp);
    }
    if(slot<READERS){
        InterlockedAnd((volatile LONG*)&bus->listeners,~(1L<<slot));
        ReleaseMutex(lease[slot]);
    }
    return 0;
}
static BOOL send_packet(const BYTE *p,DWORD n){
    if(!lock(guard,1000)) return FALSE;
    if(!bus->online){ ReleaseMutex(guard); return FALSE; }
    memcpy(bus->bytes,p,n);
    bus->len=n;
    DWORD seq=++bus->request;
    ResetEvent(reply);
    ReleaseMutex(guard);
    SetEvent(kick);
    if(WaitForSingleObject(reply,2000)!=WAIT_OBJECT_0 || !lock(guard,500)) return FALSE;
    BOOL ok=bus->completed==seq && bus->ok;
    ReleaseMutex(guard);
    return ok;
}
#include "pacing.h"
static HANDLE *handles[]={&ownerThread,&readerThread,&quit,&reply,&kick,&writer,&leader,&guard,&map};
static BOOL timing;
void transport_close(void){
    if(quit) SetEvent(quit);
    if(ownerThread) WaitForSingleObject(ownerThread,INFINITE);
    if(readerThread) WaitForSingleObject(readerThread,INFINITE);
    if(bus){ UnmapViewOfFile(bus); bus=NULL; }
    for(unsigned i=0;i<sizeof handles/sizeof *handles;i++){
        if(*handles[i]) CloseHandle(*handles[i]);
        *handles[i]=NULL;
    }
    for(unsigned p=0;p<8;p++){ if(ports[p]) CloseHandle(ports[p]); ports[p]=NULL; }
    for(unsigned i=0;i<READERS;i++){
        if(wake[i]) CloseHandle(wake[i]);
        if(lease[i]) CloseHandle(lease[i]);
        wake[i]=lease[i]=NULL;
    }
    if(timing){ timeEndPeriod(1); timing=FALSE; }
}
#include "ipc.h"
BOOL transport_open(void){
    if(!create_bus()) goto fail;
    quit=CreateEventA(NULL,TRUE,FALSE,NULL);
    if(!map || !guard || !leader || !writer || !kick || !reply || !quit) goto fail;
    bus=MapViewOfFile(map,FILE_MAP_ALL_ACCESS,0,0,sizeof(Bus));
    if(!bus || !lock(guard,1000)) goto fail;
    cursor=bus->written; epoch=bus->epoch;
    ReleaseMutex(guard);
    timing=timeBeginPeriod(1)==TIMERR_NOERROR;
    ownerThread=CreateThread(NULL,0,own,NULL,0,NULL);
    if(!ownerThread) goto fail;
    for(int i=0;i<220 && !InterlockedCompareExchange(&bus->online,0,0);i++) Sleep(10);
    if(!bus->online) goto fail;
    readerThread=CreateThread(NULL,0,listen_rx,NULL,0,NULL);
    if(readerThread) return TRUE;
fail:
    transport_close();
    return FALSE;
}








