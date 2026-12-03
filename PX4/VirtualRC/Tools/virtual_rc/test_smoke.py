#!/usr/bin/env python3
"""Smoke test GUI normal launch, camera frames, and calibrated RC profile reload."""
import json
import re
import subprocess
import tempfile
import time
from pathlib import Path
from launch_sitl import Simulation, ROOT

HERE=Path(__file__).parent
OUT=HERE/'results'

def main():
    OUT.mkdir(exist_ok=True)
    results=[]
    with tempfile.TemporaryDirectory(prefix='vrc_smoke_') as temp:
        for mode in ['normal','virtual_rc']:
            state=Path(temp) if mode=='normal' else HERE/'runtime/virtual_rc/instance_3'
            sim=Simulation(headless=(mode!='normal'),instance=3,state_dir=state,virtual_rc=(mode=='virtual_rc'))
            report={'mode':mode,'headless':sim.headless}
            try:
                sim.start(console=False)
                def cmd(name,*args):
                    p=subprocess.run([str(ROOT/'build/px4_sitl_default/bin'/('px4-'+name)),
                                      '--instance','3',*args],env=sim.env,cwd=sim.work_dir,
                                      capture_output=True,text=True,timeout=10)
                    return p
                deadline=time.monotonic()+60
                while time.monotonic()<deadline:
                    sim.check_alive()
                    if 'Startup script returned successfully' in sim.log('px4'):break
                    time.sleep(.2)
                else:raise RuntimeError('PX4 startup timeout')
                report['COM_RC_IN_MODE']=cmd('param','show','-q','COM_RC_IN_MODE').stdout.strip()
                assert report['COM_RC_IN_MODE']==('0' if mode=='virtual_rc' else '1')
                report['receiver_status']=cmd('virtual_rc','status').stdout
                if mode=='normal':
                    assert 'not running' in report['receiver_status']
                    image=subprocess.run(['gz','topic','-e','-n','1','-t','/m6_1700/down_camera','--json-output'],
                                         env=sim.env,capture_output=True,text=True,timeout=30)
                    assert image.returncode==0,(image.returncode,image.stderr)
                    data=json.loads(image.stdout)
                    report['camera']={k:v for k,v in data.items() if k!='data'}
                    report['camera']['encoded_data_bytes']=len(data.get('data',''))
                    assert int(data['width'])>0 and int(data['height'])>0 and len(data.get('data',''))>100
                else:
                    expected={'RC_CHAN_CNT':10,'RC_MAP_FLTMODE':5,'RC1_MAX':1999,'RC2_REV':-1,
                              'MC_ROLLRATE_P':.16,'MC_PITCHRATE_P':.16,'MC_YAW_P':.8}
                    report['reloaded_parameters']={}
                    for name,value in expected.items():
                        actual=float(cmd('param','show','-q',name).stdout.strip())
                        report['reloaded_parameters'][name]=actual
                        assert abs(actual-value)<1e-5,(name,actual,value)
                report['runtime_pass']=True
            except Exception as exc:
                report['runtime_pass']=False
                report['error']=repr(exc)
                raise
            finally:
                sim.close()
                report['exit_codes']=sim.exit_codes
                for name in ['px4','gazebo']:
                    (OUT/f'smoke_{mode}_{name}.log').write_text(sim.log(name))
                sim.cleanup()
                results.append(report)
                (OUT/'smoke_results.json').write_text(json.dumps(results,indent=2))
    print(json.dumps(results,indent=2))
if __name__=='__main__':main()
