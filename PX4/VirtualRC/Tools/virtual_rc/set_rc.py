#!/usr/bin/env python3
"""Adjust the running test sender through its atomic JSON control file."""
import argparse
import json
from pathlib import Path

PRESETS = {
    'neutral': [1000,1000,200,1000,200,200,200,200,200,200],
    'throttle_high': [1000,1000,1800,1000,200,200,200,200,200,200],
    'yaw_right': [1000,1000,200,1800,200,200,200,200,200,200],
    'yaw_left': [1000,1000,200,200,200,200,200,200,200,200],
    'roll_right': [1800,1000,200,1000,200,200,200,200,200,200],
    'roll_left': [200,1000,200,1000,200,200,200,200,200,200],
    'pitch_forward': [1000,200,200,1000,200,200,200,200,200,200],
    'pitch_back': [1000,1800,200,1000,200,200,200,200,200,200],
    'switches_high': [1000,1000,200,1000,1800,1800,1800,1800,1800,1800],
}
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--file',type=Path,default=Path(__file__).parent/'runtime/control.json')
    parser.add_argument('--preset',choices=PRESETS)
    parser.add_argument('--ch',action='append',default=[],help='CH=value, e.g. --ch 5=520')
    parser.add_argument('--flags',type=int,choices=[0,1,2,3])
    args=parser.parse_args()
    state=json.loads(args.file.read_text()) if args.file.exists() else {'channels':PRESETS['neutral'].copy(),'flags':0}
    if args.preset: state={'channels':PRESETS[args.preset].copy(),'flags':0}
    for assignment in args.ch:
        c,v=map(int,assignment.split('='))
        if not 1<=c<=10 or not 0<=v<=2047: parser.error('CH must be 1..10; raw SBUS 0..2047')
        state['channels'][c-1]=v
    if args.flags is not None: state['flags']=args.flags
    args.file.parent.mkdir(parents=True,exist_ok=True)
    temp=args.file.with_suffix('.tmp')
    temp.write_text(json.dumps(state))
    temp.replace(args.file)
    print(json.dumps(state))
if __name__=='__main__':main()
