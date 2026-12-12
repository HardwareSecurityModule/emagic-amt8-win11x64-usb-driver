// SPDX-License-Identifier: Apache-2.0
#pragma once
#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef DWORD_PTR Word;
typedef DWORD (WINAPI *MidiEntry)(UINT,UINT,Word,Word,Word);
static inline int data_bytes(BYTE status){
    if(status < 0x80) return -1;
    if(status < 0xf0) return (status & 0xe0)==0xc0 ? 1 : 2;
    if(status == 0xf1 || status == 0xf3) return 1;
    if(status == 0xf2) return 2;
    return (status==0xf6 || (status>=0xf8 && status!=0xff)) ? 0 : -1;
}
BOOL transport_open(void);
void transport_close(void);
BOOL transmit(unsigned port,const BYTE *msg,DWORD count);
void receive(unsigned port,BYTE b,DWORD stamp);
void discontinuity(void);

static inline DWORD monotonic_ms(void){
    LARGE_INTEGER t,f;
    QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f);
    return (DWORD)((t.QuadPart/f.QuadPart)*1000 + ((t.QuadPart%f.QuadPart)*1000)/f.QuadPart);
}
