// One producer at a time per DIN port. The USB lock covers one tagged
// transaction only. Keep a shared token balance across applications and calls.
static BOOL reserve_bytes(unsigned port,DWORD n,BOOL bulk){
    const DWORD capacity=bulk ? 10000 : 18000,rate=bulk ? 2450 : 3000;
    for(int tries=0;tries<32;tries++){
        if(!lock(guard,500)) return FALSE;
        DWORD now=monotonic_ms(),elapsed=now-bus->last[port];
        DWORD available=min(bus->credit[port],capacity);
        available=min(capacity,available+min(elapsed,100u)*rate);
        bus->last[port]=now;
        BOOL ready=available>=n*1000u;
        // Leave headroom before the next expected MIDI clock on this cable.
        DWORD age=now-bus->clockAt[port],period=bus->period[port];
        if(bulk && period>=10 && period<=125 && age<=period && period-age<=4) ready=FALSE;
        bus->credit[port]=ready ? available-n*1000u : available;
        ReleaseMutex(guard);
        if(ready) return TRUE;
        Sleep(1);
    }
    return FALSE;
}
BOOL transmit(unsigned port,const BYTE *msg,DWORD count){
    if(port>=8 || !msg || !count) return FALSE;
    for(DWORD i=0;i<count;i++) if(msg[i]==0xff || msg[i]==0xf5) return FALSE;
    // System realtime can interleave with an active SysEx transfer, even
    // on the same cable. Keep the packet lock but skip the message lock.
    if(count==1 && msg[0]>=0xf8){
        BYTE tick[4]={0xf5,(BYTE)(port+1),msg[0],0xff};
        if(!lock(writer,2000)) return FALSE;
        if(msg[0]==0xf8 && lock(guard,500)){
            DWORD now=monotonic_ms(),gap=now-bus->clockAt[port],prior=bus->period[port];
            if(gap>=10 && gap<=125){
                bus->period[port]=(prior>=10 && prior<=125) ? (prior*3+gap+2)/4 : gap;
            }else if(gap>125) bus->period[port]=0;
            bus->clockAt[port]=now;
            ReleaseMutex(guard);
        }
        BOOL delivered=send_packet(tick,sizeof tick);
        ReleaseMutex(writer);
        return delivered;
    }
    if(!lock(ports[port],30000)) return FALSE;
    BOOL bulk=count>3;
    BYTE pkt[32]={0xf5,(BYTE)(port+1)};
    BOOL ok=TRUE;
    for(DWORD sent=0;sent<count;){
        DWORD take=min(6u,count-sent);
        memcpy(pkt+2,msg+sent,take);
        DWORD len=take+2;
        if(len<32) pkt[len++]=0xff;
        if(!reserve_bytes(port,take,bulk)){ok=FALSE;break;}
        // Bulk work yields once if a real-time or channel event is in progress.
        if(bulk && !lock(writer,0)){
            Sleep(1);
            if(!lock(writer,2000)){ok=FALSE;break;}
        }else if(!bulk && !lock(writer,2000)){ok=FALSE;break;}
        ok=send_packet(pkt,len);
        ReleaseMutex(writer);
        if(!ok) break;
        sent+=take;
    }
    ReleaseMutex(ports[port]);
    return ok;
}



