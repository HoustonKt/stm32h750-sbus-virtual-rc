#!/usr/bin/env python3
"""VRC1 test transmitter. Channels are RAW SBUS, not PWM microseconds."""
import argparse
import json
from pathlib import Path
import math
import socket
import struct
import time
import zlib

def packet(seq, channels, flags=0, sample_us=None):
    if len(channels)!=10 or any(not 0<=v<=2047 for v in channels):
        raise ValueError("exactly ten raw SBUS channels in 0..2047 required")
    if flags & ~3: raise ValueError("unknown flags")
    stamp=time.monotonic_ns()//1000 if sample_us is None else sample_us
    body=struct.pack("<4sBBBBIQ10H",b"VRC1",1,flags,10,0,seq&0xffffffff,stamp,*channels)
    return body+struct.pack("<I",zlib.crc32(body)&0xffffffff)

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host",default="127.0.0.1");ap.add_argument("--port",type=int,default=14600)
    ap.add_argument("--rate",type=float,default=50);ap.add_argument("--seconds",type=float,default=0)
    ap.add_argument("--channels",default="1000,1000,200,1000,200,200,200,200,200,200")
    ap.add_argument("--pattern",choices=["hold","sweep","modes","calibrate"],default="hold")
    ap.add_argument("--flags",type=int,choices=[0,1,2,3],default=0)
    ap.add_argument("--freeze-after",type=float,help="repeat exactly the last frame after N seconds")
    ap.add_argument("--failsafe-after",type=float,help="send new frames with failsafe flag after N seconds")
    ap.add_argument("--bind-port",type=int,default=0)
    ap.add_argument("--control-file",type=Path,help="JSON channels/flags updated atomically; invalid file stops sender")
    args=ap.parse_args()
    if not 1<=args.rate<=200 or not 1<=args.port<=65535: ap.error("rate 1..200; port 1..65535")
    base=[int(v) for v in args.channels.split(",")];packet(0,base)
    sock=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);sock.bind(("0.0.0.0",args.bind_port))
    start=time.monotonic();seq=0;previous=None
    print("Sending VRC1 from",sock.getsockname(),"to",(args.host,args.port),flush=True)
    print("Restart virtual_rc when restarting this sender (peer/sequence/source clock lock). Ctrl+C simulates loss.",flush=True)
    try:
        while not args.seconds or time.monotonic()-start<args.seconds:
            t=time.monotonic()-start;ch=base.copy()
            if args.pattern=="sweep":
                # Low throttle retained; primary/auxiliary axes exercise independently.
                for i in [0,1,3,5,6,7,8,9]: ch[i]=round(1000+700*math.sin(t*.7+i))
            elif args.pattern=="modes": ch[4]=[200,520,840,1160,1480,1800][int(t/3)%6]
            elif args.pattern=="calibrate":
                # Do NOT use while armed. See README for deterministic QGC calibration control.
                for i in range(10): ch[i]=round(1000+800*math.sin(t*.6+i*.2))
            control={}
            if args.control_file:
                control=json.loads(args.control_file.read_text())
                ch=control.get("channels",ch)
            flags=control.get("flags",args.flags) | (2 if args.failsafe_after is not None and t>=args.failsafe_after else 0)
            if previous is None or args.freeze_after is None or t<args.freeze_after:
                previous=packet(seq,ch,flags);seq=(seq+1)&0xffffffff
            sock.sendto(previous,(args.host,args.port));time.sleep(1/args.rate)
    except KeyboardInterrupt: pass
    finally: sock.close()
if __name__=="__main__":main()
