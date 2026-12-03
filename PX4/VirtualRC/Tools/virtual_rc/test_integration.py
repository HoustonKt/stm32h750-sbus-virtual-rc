#!/usr/bin/env python3
"""Real PX4 process integration tests, Gazebo clock, without arming."""
import json,os,re,shutil,socket,subprocess,tempfile,threading,time
from pathlib import Path
from send_rc import packet
ROOT=Path(__file__).resolve().parents[2]
OUT=Path(__file__).parent/'results'
BIN=ROOT/'build/px4_sitl_default/bin'
def main():
    OUT.mkdir(exist_ok=True)
    results=[]
    (OUT/'listeners.log').write_text('')
    with tempfile.TemporaryDirectory(prefix='vrc_integration_') as tmp:
        work=Path(tmp)
        from launch_sitl import Simulation
        sim=Simulation(headless=True,instance=8,virtual_rc=True,rc_port=14608,state_dir=work)
        sim.start(console=False)
        env=sim.env;proc=sim.px4
        def cmd(name,*args):
            return subprocess.run([str(BIN/('px4-'+name)),'--instance','8',*args],env=env,cwd=work,
                                  capture_output=True,text=True,timeout=8)
        def topic(name):
            r=cmd('listener',name,'-n','1')
            with open(OUT/'listeners.log','a') as f:f.write(chr(10)+name+chr(10)+r.stdout+r.stderr)
            assert r.returncode==0,(name,r.stdout,r.stderr)
            return r.stdout.replace('True','true').replace('False','false')
        def value(text,key):
            for line in text.splitlines():
                if line.strip().startswith(key+':'): return line.strip().split(':',1)[1].strip()
            raise AssertionError((key,text))
        def check(name,ok,detail=''):
            results.append(dict(name=name,pass_=bool(ok),detail=detail))
            assert ok,(name,detail)
        state={'channels':[200,1000,200,1400,200,300,500,700,1500,1700],'flags':0,'mode':'normal'}
        stop=threading.Event()
        sock=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);sock.bind(('127.0.0.1',0))
        foreign=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
        def send():
            seq=0;previous=None
            while not stop.is_set():
                mode=state['mode']
                if mode=='normal':
                    previous=packet(seq,state['channels'],state['flags']);seq=(seq+1)&0xffffffff
                    sock.sendto(previous,('127.0.0.1',14608))
                elif mode=='foreign':
                    foreign.sendto(packet(seq,state['channels']),('127.0.0.1',14608));seq+=1
                elif mode=='duplicate' and previous:sock.sendto(previous,('127.0.0.1',14608))
                elif mode=='badcrc' and previous:sock.sendto(previous[:-1]+bytes([previous[-1]^255]),('127.0.0.1',14608))
                elif mode=='old' and previous:sock.sendto(packet((seq-20)&0xffffffff,state['channels']),('127.0.0.1',14608))
                elif mode=='frozen_sample' and previous:
                    import struct
                    sock.sendto(packet(seq,state['channels'],sample_us=struct.unpack_from('<Q',previous,12)[0]),('127.0.0.1',14608));seq+=1
                time.sleep(.02)
        th=None
        try:
            for _ in range(600):
                if proc.poll() is not None:raise RuntimeError(sim.log('px4'))
                if 'native SBUS -> input_rc' in sim.log('px4'):break
                time.sleep(.1)
            else:raise RuntimeError('PX4 startup timeout')
            for c in range(1,11):
                for suffix,v in [('MIN',999),('MAX',1999),('TRIM',1499)]:
                    cmd('param','set',f'RC{c}_{suffix}',str(v))
            cmd('param','set','RC_CHAN_CNT','10')
            time.sleep(.5)
            check('starts_without_sender_lost','rc_lost: true' in topic('input_rc'))
            th=threading.Thread(target=send);th.start();time.sleep(1)
            raw=topic('input_rc')
            expected=[int(v*.625+.5)+874 for v in state['channels']]
            actual=[int(v) for v in value(raw,'values').strip('[]').replace(',',' ').split()]
            check('ten_channels_native_sbus_pwm',actual[:10]==expected and value(raw,'channel_count')=='10',str(actual))
            check('valid_signal','rc_lost: false' in raw and 'rc_failsafe: false' in raw)
            channels=topic('rc_channels');manual=topic('manual_control_setpoint')
            check('native_rc_update',value(channels,'channel_count')=='10',channels)
            check('native_manual_control','valid: true' in manual,manual)
            slots=[]
            for ch in [200,520,840,1160,1480,1800]:
                state['channels'][4]=ch;time.sleep(.35)
                slots.append(int(value(topic('manual_control_switches'),'mode_slot')))
            check('CH5_six_slots',slots==[1,2,3,4,5,6],str(slots))
            # Explicit fail flag invalidates immediately and cannot refresh valid timestamp.
            state['flags']=2;time.sleep(.08);raw=topic('input_rc')
            check('explicit_failsafe','rc_failsafe: true' in raw)
            stamp=value(raw,'timestamp_last_signal').split()[0];time.sleep(.15)
            check('failsafe_does_not_refresh',value(topic('input_rc'),'timestamp_last_signal').split()[0]==stamp)
            state['flags']=0;time.sleep(.4)
            for mode in ['duplicate','old','frozen_sample','badcrc','silence','foreign']:
                stamp=value(topic('input_rc'),'timestamp_last_signal').split()[0]
                state['mode']=mode;time.sleep(.5);raw=topic('input_rc')
                check(mode+'_times_out','rc_lost: true' in raw,raw)
                # Last frame may race transition, but must remain unchanged throughout loss.
                frozen=value(raw,'timestamp_last_signal').split()[0];time.sleep(.1)
                check(mode+'_cannot_refresh',value(topic('input_rc'),'timestamp_last_signal').split()[0]==frozen)
                state['mode']='normal';time.sleep(.4)
                check(mode+'_fresh_recovery','rc_lost: false' in topic('input_rc'))
            state['flags']=1;time.sleep(.5)
            check('persistent_frame_drop_times_out','rc_lost: true' in topic('input_rc'))
            state['flags']=0;time.sleep(.4)
            status=cmd('virtual_rc','status');check('status_counters','accepted=' in status.stdout,status.stdout)
            stop.set();th.join();th=None
            cmd('virtual_rc','stop')
            check('stop_publishes_loss','rc_lost: true' in topic('input_rc'))
            check('restart',cmd('virtual_rc','start','-p','14608').returncode==0)
            cmd('virtual_rc','stop')
        finally:
            stop.set()
            if th:th.join(timeout=2)
            sock.close();foreign.close()
            sim.close()
            for name in ['px4','gazebo']:
                (OUT/f'integration_{name}.log').write_text(sim.log(name))
            sim.cleanup()
            (OUT/'integration_results.json').write_text(json.dumps(results,indent=2))
    print(json.dumps(results,indent=2))
if __name__=='__main__':main()
