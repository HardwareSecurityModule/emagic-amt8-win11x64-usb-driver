// SPDX-License-Identifier: Apache-2.0
#include "amt.h"
#include <mmiscapi.h>
enum { LIMIT=64 };
typedef struct {
    Word token,fn,context;
    HDRVR device;
    DWORD flags,port,refs,origin,first;
    BOOL input,started,syx,dropping;
    BYTE status,used,want;
    DWORD packed;
    MIDIHDR *head,*tail;
} Client;
static Client clients[LIMIT];
static SRWLOCK state=SRWLOCK_INIT,lifetime=SRWLOCK_INIT;
static unsigned active;
static Word serial;
#define enter() AcquireSRWLockExclusive(&state)
#define leave() ReleaseSRWLockExclusive(&state)

static void notify(Client *c,UINT type,Word a,Word b){
    if(!c->fn) return;
    c->refs++;
    leave();
    DriverCallback(c->fn,c->flags,c->device,type,c->context,a,b);
    enter();
    c->refs--;
}
static void clear_parser(Client *c){
    c->syx=c->dropping=FALSE;
    c->status=c->used=c->want=0;
    c->packed=0;
}
static void complete(Client *c,UINT type){
    MIDIHDR *h=c->head;
    c->head=h->lpNext;
    if(!c->head) c->tail=NULL;
    h->lpNext=NULL;
    h->dwFlags=(h->dwFlags & ~MHDR_INQUEUE)|MHDR_DONE;
    notify(c,type,(Word)h,c->first);
}
static void reset_input(Client *c,BOOL all){
    c->started=FALSE;
    clear_parser(c);
    if(!all){
        if(c->head && c->head->dwBytesRecorded) complete(c,MIM_LONGDATA);
        return;
    }
    // Detach first: buffers requeued by callbacks belong to the next start.
    MIDIHDR *list=c->head;
    c->head=c->tail=NULL;
    while(list){
        MIDIHDR *h=list;
        list=h->lpNext;
        h->lpNext=NULL;
        h->dwFlags=(h->dwFlags & ~MHDR_INQUEUE)|MHDR_DONE;
        notify(c,MIM_LONGDATA,(Word)h,h->dwBytesRecorded ? c->first : 0);
    }
}
void discontinuity(void){
    enter();
    for(unsigned i=0;i<LIMIT;i++){
        Client *c=clients+i;
        if(!c->token || !c->input || !c->started) continue;
        clear_parser(c);
        if(c->head && c->head->dwBytesRecorded) complete(c,MIM_LONGERROR);
    }
    leave();
}
static void parse(Client *c,BYTE b,DWORD t){
    if(b>=0xf8){ notify(c,MIM_DATA,b,t); return; }
    if(c->syx && b>=0x80 && b!=0xf7){
        clear_parser(c);
        if(c->head && c->head->dwBytesRecorded) complete(c,MIM_LONGERROR);
        if(!c->started) return;
    }
    if(b==0xf0){ clear_parser(c); c->syx=TRUE; }
    if(c->syx){
        MIDIHDR *h=c->head;
        if(b==0xf7) c->syx=FALSE;
        if(!h || c->dropping){ c->dropping=TRUE; return; }
        if(!h->lpData || h->dwBytesRecorded>=h->dwBufferLength){
            c->dropping=TRUE; complete(c,MIM_LONGERROR); return;
        }
        if(!h->dwBytesRecorded) c->first=t;
        h->lpData[h->dwBytesRecorded++]=(char)b;
        if(!c->syx || h->dwBytesRecorded==h->dwBufferLength) complete(c,MIM_LONGDATA);
        return;
    }
    if(b>=0x80){
        int n=data_bytes(b);
        clear_parser(c);
        if(n<0) return;
        if(!n){ notify(c,MIM_DATA,b,t); return; }
        c->status=b; c->want=(BYTE)n; c->packed=b; c->first=t;
        return;
    }
    if(!c->status) return;
    if(!c->used && !c->packed){ c->first=t; c->packed=c->status; }
    c->packed|=(DWORD)b << (8*++c->used);
    if(c->used==c->want){
        DWORD msg=c->packed;
        c->used=0; c->packed=0;
        if(c->status>=0xf0) c->status=0;
        notify(c,MIM_DATA,msg,c->first);
    }
}
void receive(unsigned port,BYTE b,DWORD stamp){
    enter();
    for(unsigned i=0;i<LIMIT;i++){
        Client *c=clients+i;
        if(c->token && c->input && c->started && c->port==port && (LONG)(stamp-c->origin)>=0)
            parse(c,b,stamp-c->origin);
    }
    leave();
}
static DWORD open_client(UINT port,BOOL input,Word user,MIDIOPENDESC *d,DWORD flags){
    if(!user || !d) return MMSYSERR_INVALPARAM;
    if(flags & MIDI_IO_STATUS && !input) return MMSYSERR_NOTSUPPORTED;
    AcquireSRWLockExclusive(&lifetime);
    if(!active && !transport_open()){
        ReleaseSRWLockExclusive(&lifetime);
        return MMSYSERR_NODRIVER;
    }
    enter();
    Client *c=NULL;
    for(unsigned i=0;i<LIMIT;i++) if(!clients[i].token){ c=clients+i; break; }
    if(!c){
        leave(); ReleaseSRWLockExclusive(&lifetime); return MMSYSERR_ALLOCATED;
    }
    do {
        serial++;
        if(!serial) serial++;
        BOOL inUse=FALSE;
        for(unsigned i=0;i<LIMIT;i++) if(clients[i].token==serial){ inUse=TRUE; break; }
        if(!inUse) break;
    } while(TRUE);
    *c=(Client){.token=serial,.fn=d->dwCallback,.context=d->dwInstance,.device=(HDRVR)d->hMidi,
        .flags=(flags>>16)&DCB_TYPEMASK,.port=port,.input=input};
    *(Word*)user=c->token;
    active++;
    ReleaseSRWLockExclusive(&lifetime);
    notify(c,input ? MIM_OPEN : MOM_OPEN,0,0);
    leave();
    return 0;
}
static DWORD close_client(Client *c){
    if(c->head || c->refs){ leave(); return MIDIERR_STILLPLAYING; }
    c->started=FALSE;
    notify(c,c->input ? MIM_CLOSE : MOM_CLOSE,0,0);
    c->token=0;
    leave();
    AcquireSRWLockExclusive(&lifetime);
    if(!--active) transport_close();
    ReleaseSRWLockExclusive(&lifetime);
    return 0;
}
static DWORD header_check(MIDIHDR *h,Word size){
    if(!h || size<offsetof(MIDIHDR,dwOffset) || !h->lpData || !h->dwBufferLength)
        return MMSYSERR_INVALPARAM;
    if(h->dwFlags & MHDR_INQUEUE) return MIDIERR_STILLPLAYING;
    return 0;
}
static DWORD enqueue(Client *c,MIDIHDR *h,Word size){
    DWORD r=header_check(h,size);
    if(r) return r;
    if(!(h->dwFlags&MHDR_PREPARED)) return MIDIERR_UNPREPARED;
    h->dwBytesRecorded=0; h->lpNext=NULL;
    h->dwFlags=(h->dwFlags & ~MHDR_DONE)|MHDR_INQUEUE;
    if(c->tail) c->tail->lpNext=h;
    else c->head=h;
    c->tail=h;
    return 0;
}

static DWORD send_locked(Client *c,const BYTE *data,DWORD len){
    c->refs++;
    leave();
    BOOL ok=transmit(c->port,data,len);
    enter();
    c->refs--;
    return ok ? MMSYSERR_NOERROR : MMSYSERR_ERROR;
}
static DWORD message(BOOL input,UINT port,UINT msg,Word user,Word a,Word b){
    if(msg==DRVM_INIT || msg==DRVM_EXIT || msg==DRVM_ENABLE || msg==DRVM_DISABLE) return 0;
    if(msg==(input ? MIDM_GETNUMDEVS : MODM_GETNUMDEVS)) return 8;
    if(port>=8) return MMSYSERR_BADDEVICEID;
    if(msg==(input ? MIDM_GETDEVCAPS : MODM_GETDEVCAPS)){
        if(!a) return MMSYSERR_INVALPARAM;
        MIDIINCAPSW in={.vDriverVersion=0x0100};
        MIDIOUTCAPSW out={.vDriverVersion=0x0100,.wTechnology=MOD_MIDIPORT,.wChannelMask=0xffff};
        swprintf(input ? in.szPname : out.szPname,MAXPNAMELEN,L"AMT8-%ls:%u",input ? L"in":L"out",port+1);
        if(input) memcpy((void*)a,&in,min(b,sizeof in));
        else memcpy((void*)a,&out,min(b,sizeof out));
        return 0;
    }
    if(msg==(input ? MIDM_OPEN : MODM_OPEN))
        return open_client(port,input,user,(MIDIOPENDESC*)a,(DWORD)b);
    enter();
    Client *c=NULL;
    for(unsigned i=0;i<LIMIT;i++)
        if(user && clients[i].token==user && clients[i].port==port && clients[i].input==input){
            c=clients+i; break;
        }
    if(!c){ leave(); return MMSYSERR_INVALHANDLE; }
    if(msg==(input ? MIDM_CLOSE : MODM_CLOSE)) return close_client(c);
    MIDIHDR *h=(MIDIHDR*)a;
    DWORD r=0;
    if(msg==(input ? MIDM_PREPARE : MODM_PREPARE) || msg==(input ? MIDM_UNPREPARE : MODM_UNPREPARE)){
        r=header_check(h,b);
        if(!r){
            if(msg==MIDM_PREPARE || msg==MODM_PREPARE) h->dwFlags|=MHDR_PREPARED;
            else h->dwFlags&=~MHDR_PREPARED;
        }
    }else if(input){
        switch(msg){
            case MIDM_ADDBUFFER: r=enqueue(c,h,b); break;
            case MIDM_START: if(!c->started){ c->origin=monotonic_ms(); c->started=TRUE; } break;
            case MIDM_STOP: reset_input(c,FALSE); break;
            case MIDM_RESET: reset_input(c,TRUE); break;
            default: r=MMSYSERR_NOTSUPPORTED;
        }
    }else{
        switch(msg){
            case MODM_DATA:{
                int n=data_bytes((BYTE)a);
                r=n<0 ? MMSYSERR_INVALPARAM : send_locked(c,(BYTE*)&a,(DWORD)n+1);
                break;
            }
            case MODM_LONGDATA:
                r=header_check(h,b);
                if(!r && !(h->dwFlags & MHDR_PREPARED)) r=MIDIERR_UNPREPARED;
                if(!r){
                    h->dwFlags=(h->dwFlags & ~MHDR_DONE)|MHDR_INQUEUE;
                    r=send_locked(c,(BYTE*)h->lpData,h->dwBufferLength);
                    h->dwFlags=(h->dwFlags & ~MHDR_INQUEUE)|MHDR_DONE;
                    if(!r) notify(c,MOM_DONE,a,0);
                }
                break;
            case MODM_RESET:{
                BYTE reset[96];
                for(int i=0;i<16;i++){
                    BYTE *p=reset+6*i;
                    p[0]=p[3]=0xb0+i; p[1]=64; p[4]=123; p[2]=p[5]=0;
                }
                r=send_locked(c,reset,sizeof reset); break;
            }
            default: r=MMSYSERR_NOTSUPPORTED;
        }
    }
    leave();
    return r;
}
__declspec(dllexport) DWORD WINAPI midMessage(UINT dev,UINT msg,Word u,Word a,Word b){
    return message(TRUE,dev,msg,u,a,b);
}
__declspec(dllexport) DWORD WINAPI modMessage(UINT dev,UINT msg,Word u,Word a,Word b){
    return message(FALSE,dev,msg,u,a,b);
}
__declspec(dllexport) LRESULT CALLBACK DriverProc(DWORD_PTR id,HDRVR driver,UINT msg,LPARAM a,LPARAM b){
    switch(msg){
        case DRV_LOAD: case DRV_ENABLE: case DRV_OPEN: case DRV_CLOSE:
        case DRV_DISABLE: case DRV_FREE: return 1;
        case DRV_INSTALL: case DRV_REMOVE: return DRVCNF_OK;
        case DRV_QUERYCONFIGURE: return 0;
        default: return DefDriverProc(id,driver,msg,a,b);
    }
}




