"""Bluetooth status of a Frost --media-platform build (7E 23).

Read-only by default: the mode, the link, the controller Frost found and
how well its connection events are answered. --mode changes the volatile
Bluetooth mode only; the saved BLUETOOTH setting returns at the next start.
No flash, preset write or reset is performed.
"""
import argparse
import json
from pathlib import Path
import struct
import sys
import time

MODES=('off','on','controller')
STATES=('off','advertising','connected','scanning','initiating')
DISCOVERY=('idle','service','characteristic','descriptor','enable','ready','failed')

def name(table,i):return table[i] if i<len(table) else str(i)

def decode(r):
    """The 64-byte 7E 23 reply as a dictionary."""
    if len(r)!=64 or r[0]!=0x7e or r[1]!=0x23 or r[2]!=1:raise ValueError('not a 7E 23 status')
    adverts,heard,requests,links,connects,disconnects,answered,missed,notifications,errors=struct.unpack_from('<10I',r,24)
    events=answered+missed
    return dict(mode=name(MODES,r[3]),state=name(STATES,r[4]),central=bool(r[5]),discovery=name(DISCOVERY,r[6]),
        last_end_reason='%02X'%r[7],channels=r[8],channel_map=bytes(r[17:22]).hex(),controller_known=bool(r[9]&1),
        controller=':'.join('%02X'%b for b in reversed(r[10:16])),controller_address='random' if r[16] else 'public',
        advertisements_heard=adverts,controller_heard=heard,requests_sent=requests,links=links,connects=connects,
        disconnects=disconnects,events_answered=answered,events_missed=missed,
        answered_percent=round(100*answered/events,1) if events else None,midi_notifications=notifications,
        core_error_types='%04X'%(errors&0xFFFF),core_restarts=errors>>16)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage',type=Path,required=True,help='a stage (or platform checkout) whose tools/ has gp5tool.py')
    p.add_argument('--mode',choices=MODES)
    a=p.parse_args()
    sys.path.insert(0,str((a.stage/'tools').resolve()))
    import gp5tool
    ports=gp5tool.MidiPorts()
    names=[n for n in ports.names() if gp5tool.OPEN_PORT in n]
    if len(names)!=1:raise SystemExit('Expected exactly one GP-5 running Frost')
    link=ports.open(names[0])
    try:
        time.sleep(.3)
        q=b'\x7e\x23'+(bytes([MODES.index(a.mode)]) if a.mode else b'')
        r=gp5tool.ask(link,q,b'\x7e\x23',2.0)
        if r is None or len(r)!=64 or r[2]!=1:raise SystemExit('No Bluetooth status; this build may not enable USB audio/BLE')
        print(json.dumps(decode(bytes(r)),indent=2))
    finally:link.close()

if __name__=='__main__':main()
