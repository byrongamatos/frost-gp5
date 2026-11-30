"""Bluetooth status of a Frost --media-platform build (7E 23).

Read-only by default: prints the mode, link state, counters and the controller heard.
--mode changes the volatile Bluetooth mode (not saved). The development options
(--adv, --trace, --peek, --poke, --cfg) read or tune the controller-mode driver.
No flash, preset write or reset is performed.
"""
import argparse
import json
from pathlib import Path
import struct
import sys
import time

MODES=('off','peripheral','controller','controller-active')
STATES=('off','advertising','connected','scanning','initiating')
ATT=('idle','service','characteristic','descriptor','enable','ready','failed')
CFG=('scan_win','scan_period','init_format','interval','winsize','winoffset','irq_delay','aim','sweep',
     'cs_winoffset','peer_at','peer_type_at','flags','timeout','cntl_high','master_rxwin')

def name(table,i):return table[i] if i<len(table) else str(i)

def status(r):
    w=struct.unpack_from('<18I',r,3);t=r[75:]
    return dict(mode=name(MODES,w[0]&255),state=name(STATES,w[0]>>8&255),central=bool(w[0]>>16&255),
        att=name(ATT,w[0]>>24),events=w[1],rx_ok=w[2],rx_err=w[3],late=w[4],errors=w[5],connects=w[6],
        disconnects=w[7]&0xFFFFFF,last_reason='%02X'%(w[7]>>24),midi_rx=w[8],adv_seen=w[9],target_seen=w[10],
        requests_sent=w[11],links=w[12],ll_rx=w[13],att_rx=w[14],tx_ok=w[15],rx_none=w[16],trace_n=w[17],
        peer=':'.join('%02X'%b for b in reversed(t[0:6])),peer_random=bool(t[6]),peer_rssi=t[7],heard=bool(t[8]&1),
        peer_channel=t[8]>>1,att_error=t[9],midi_handle=t[10],cccd_handle=t[11],attempt=t[12],notifications=t[13],
        error_types='%04X'%(t[14]|t[15]<<8) if len(t)>15 else None,recoveries=t[16] if len(t)>16 else None)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage',type=Path,required=True,help='a folder whose tools/ has gp5tool.py (a stage or the platform checkout)')
    p.add_argument('--mode',choices=MODES)
    p.add_argument('--adv',action='store_true',help='the advertisers heard while scanning')
    p.add_argument('--trace',action='store_true',help='the controller-mode trace')
    p.add_argument('--peek',nargs=3,metavar=('SPACE','OFFSET','COUNT'),help='em|ble|bt, offset, count (bytes or words)')
    p.add_argument('--poke',nargs=3,metavar=('SPACE','OFFSET','VALUE'))
    p.add_argument('--cfg',nargs='*',metavar='NAME=VALUE')
    a=p.parse_args()
    sys.path.insert(0,str((a.stage/'tools').resolve()))
    import gp5tool
    ports=gp5tool.MidiPorts()
    names=[n for n in ports.names() if gp5tool.OPEN_PORT in n]
    if len(names)!=1:raise SystemExit('Expected exactly one GP-5 running Frost')
    link=ports.open(names[0])
    def ask(body):
        r=gp5tool.ask(link,b'\x7e\x23'+bytes(body),b'\x7e\x23',2.0)
        if r is None or len(r)<3 or r[2]!=body[0]:raise SystemExit('No Bluetooth status; this build may not include controller mode')
        return bytes(r)
    space=dict(em=0,ble=1,bt=2)
    try:
        time.sleep(.3)
        if a.cfg is not None:
            for item in a.cfg:
                k,v=item.split('=');ask([4,CFG.index(k)]+list(struct.pack('<H',int(v,0))))
            r=ask([4,0]+list(struct.pack('<H',struct.unpack_from('<H',ask([4,0,16,0]),3)[0])))
            print(json.dumps(dict(zip(CFG,struct.unpack_from('<16H',r,3)))))
        if a.poke:
            s=space[a.poke[0]];ask([3,s]+list(struct.pack('<H',int(a.poke[1],0)))+list(struct.pack('<I',int(a.poke[2],0))))
        if a.peek:
            s=space[a.peek[0]];off=int(a.peek[1],0);n=int(a.peek[2],0);step=80 if s==0 else 20
            out=b''
            for i in range(0,n,step):
                c=min(step,n-i);out+=ask([2,s]+list(struct.pack('<H',off+i*(1 if s==0 else 4)))+[c])[3:]
            if s==0:
                for i in range(0,len(out),16):print('%03X  %s'%(off+i,' '.join('%02X'%b for b in out[i:i+16])))
            else:
                for i,v in enumerate(struct.unpack('<%dI'%(len(out)//4),out)):print('%03X  %08X'%(off+4*i,v))
        if a.mode:print(json.dumps(status(ask([1,MODES.index(a.mode)])),indent=2))
        elif not (a.adv or a.trace or a.peek or a.poke or a.cfg is not None):print(json.dumps(status(ask([0])),indent=2))
        if a.adv:
            for i in range(8):
                r=ask([6,i])[3:]
                if not r[9]:continue
                print('%s %s type %d rssi %3d ch %2d x%-3d %s%s'%(':'.join('%02X'%b for b in reversed(r[0:6])),
                    'random' if r[6]&16 else 'public',r[6]&15,r[7],r[8],r[9],
                    bytes(b for b in r[10:18] if 32<=b<127).decode(),'  <== controller' if r[6]&128 else ''))
        if a.trace:
            r=ask([5,0,0]);start,total=struct.unpack_from('<HH',r,3)
            while start<total:
                r=ask([5]+list(struct.pack('<H',start)));f,total=struct.unpack_from('<HH',r,3)
                words=struct.unpack('<%dI'%((len(r)-7)//4),r[7:])
                if not words:break
                for i,v in enumerate(words):print('%5d  %02X  %06X'%(f+i,v>>24,v&0xFFFFFF))
                start=f+len(words)
    finally:link.close()

if __name__=='__main__':main()
