#!/usr/bin/env python3
"""Launch v1.18 M6 Gazebo SITL with optional UDP Virtual RC.

Run inside Linux/WSL. CLI launches keep PX4 parameters and flight logs in Tools/virtual_rc/runtime.
Gazebo runtime files remain temporary. Library callers stay isolated unless they
explicitly supply state_dir. Ctrl+C stops this launch's processes only.
"""
import argparse
import fcntl
import ipaddress
import json
import os
import resource
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(__file__).resolve().parent/'assets'


def detect_qgc_host():
    """Windows endpoint for WSL NAT; localhost for mirrored/native Linux."""
    if not os.environ.get('WSL_DISTRO_NAME'):
        return '127.0.0.1'
    if shutil.which('wslinfo'):
        mode=subprocess.run(['wslinfo','--networking-mode'],capture_output=True,text=True,timeout=5).stdout.strip()
        if mode=='mirrored': return '127.0.0.1'
    result=subprocess.run(['ip','-j','-4','route','show','default'],capture_output=True,text=True,check=True,timeout=5)
    for route in json.loads(result.stdout):
        if route.get('gateway'): return str(ipaddress.IPv4Address(route['gateway']))
    raise RuntimeError('Cannot find Windows host. Supply --qgc-host <Windows IPv4 address>.')


class Simulation:
    def __init__(self, px4_root=str(ROOT), headless=True, instance=3, qgc_host=None, qgc_port=14550, state_dir=None, virtual_rc=False, rc_port=14600, rc_bind='127.0.0.1'):
        self.px4_root = Path(px4_root)
        self.virtual_rc=virtual_rc
        self.rc_port=rc_port
        self.rc_bind=str(ipaddress.IPv4Address(rc_bind))
        if not 1<=rc_port<=65535: raise ValueError('Invalid Virtual RC port')
        # Prevent multi-GB core dumps if the installed renderer crashes at shutdown.
        resource.setrlimit(resource.RLIMIT_CORE,(0,0))
        self.headless, self.instance = headless, instance
        self.qgc_host=str(ipaddress.IPv4Address(qgc_host)) if qgc_host else None
        if not 1<=qgc_port<=65535: raise ValueError('Invalid QGC UDP port')
        self.qgc_port=qgc_port
        self.temp = tempfile.TemporaryDirectory(prefix='m6_1700_sitl_')
        self.run_dir = Path(self.temp.name)
        self.state_dir = Path(state_dir).expanduser().resolve() if state_dir is not None else None
        self.work_dir = self.state_dir if self.state_dir is not None else self.run_dir/'work'
        self.state_lock = None
        self.processes, self.handles = [], []
        self.env = os.environ.copy()
        if os.environ.get('WSL_DISTRO_NAME'):
            # This workstation has a verified RTX 5060. An explicit environment
            # choice still takes precedence; other systems can select their GPU.
            self.env.setdefault('MESA_D3D12_DEFAULT_ADAPTER_NAME','NVIDIA')
        self.env['GZ_PARTITION'] = f'm6_1700_{os.getpid()}'
        self.env['GZ_SIM_RESOURCE_PATH'] = str(OUT/'models') + ':' + self.env.get('GZ_SIM_RESOURCE_PATH','')
        self.env['PROTOCOL_BUFFERS_PYTHON_IMPLEMENTATION'] = 'python'
        self.exit_codes = {}

    def prepare_work_dir(self):
        """Reuse persistent PX4 rootfs data; lock it against concurrent launches."""
        self.work_dir.mkdir(parents=True, exist_ok=True)
        if self.state_dir is not None and self.state_lock is None:
            lock = open(self.state_dir/'.launch.lock', 'a+')
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError as exc:
                lock.close()
                raise RuntimeError(f'PX4 state directory is already in use: {self.state_dir}') from exc
            self.state_lock = lock
        # PX4 recreates its etc symlink on each start. Refuse an unrelated real
        # directory rather than silently running stale startup scripts.
        etc = self.work_dir/'etc'
        if etc.exists() and not etc.is_symlink():
            raise RuntimeError(f'Expected PX4-managed etc symlink, found another entry: {etc}')
        return self.work_dir

    def start(self, console=False):
        build = self.px4_root/'build'/'px4_sitl_default'
        binary = build/'bin'/'px4'
        if not binary.is_file(): raise RuntimeError(f'PX4 binary missing: {binary}')
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as probe:
            try: probe.bind(('0.0.0.0',18570+self.instance))
            except OSError as exc:
                raise RuntimeError(f'UDP {18570+self.instance} is already in use. Stop the existing instance before launching another.') from exc
        # Startup scripts are private copies; persistent user data is separate
        # from both these transient scripts and the PX4 repository/build.
        work = self.prepare_work_dir()
        rootfs = self.run_dir/'rootfs'; rootfs.mkdir()
        shutil.copytree(build/'etc',rootfs/'etc')
        shutil.copy2(OUT/'px4'/'4060_gz_m6_1700',rootfs/'etc'/'init.d-posix'/'airframes')
        # Persistent profiles are separate for RC and ordinary joystick operation.
        self.env['PX4_PARAM_COM_RC_IN_MODE']='0' if self.virtual_rc else '1'
        if self.virtual_rc:
            script=rootfs/'etc/init.d-posix/rcS'
            script.write_text(script.read_text()+chr(10)+f'virtual_rc start -p {self.rc_port} -b {self.rc_bind} -t 250'+chr(10))
        if not (work/'parameters.bson').exists() and not (work/'parameters_backup.bson').exists():
            metadata=json.loads((build/'parameters.json').read_text())
            params={p['name']:p for p in metadata['parameters']}
            for line in (Path(__file__).parent/'tuned_attitude.params').read_text().splitlines():
                if not line or line.startswith('#'): continue
                fields=line.split();name=fields[2];value=float(fields[3]);meta=params[name]
                if not meta.get('min',float('-inf'))<=value<=meta.get('max',float('inf')):
                    raise RuntimeError(f'Tuning parameter out of v1.18 range: {name}')
                self.env['PX4_PARAM_'+name]=str(value)
            if self.virtual_rc:
                defaults={'RC_MAP_ROLL':1,'RC_MAP_PITCH':2,'RC_MAP_THROTTLE':3,'RC_MAP_YAW':4,
                          'RC_MAP_FLTMODE':5,'RC_MAP_AUX1':6,'RC_MAP_AUX2':7,
                          'RC_MAP_AUX3':8,'RC_MAP_AUX4':9,'RC_MAP_AUX5':10,
                          'COM_FLTMODE1':1,'COM_FLTMODE2':2,'COM_FLTMODE3':8,
                          'COM_FLTMODE4':3,'COM_FLTMODE5':4,'COM_FLTMODE6':5}
                for name,value in defaults.items(): self.env['PX4_PARAM_'+name]=str(value)
        if self.qgc_host:
            # Change only this run's copied GCS startup command. Offboard ports
            # remain separate; no LAN broadcast and no PX4 repository edits.
            rc=rootfs/'etc'/'init.d-posix'/'px4-rc.mavlink'
            source=rc.read_text()
            old='mavlink start -x -u $udp_gcs_port_local -r 4000000 -f'
            if source.count(old)!=1: raise RuntimeError('Unrecognized PX4 GCS startup command; check PX4 version.')
            new=old+f' -t {self.qgc_host} -o {self.qgc_port}'
            rc.write_text(source.replace(old,new))
            self.env['PX4_PARAM_COM_RC_IN_MODE']='0' if self.virtual_rc else '1'
            self.env['PX4_PARAM_MIS_TAKEOFF_ALT']='3'
        self.env.update(PX4_SYS_AUTOSTART='4060',PX4_SIMULATOR='gz',PX4_SIM_MODEL='gz_m6_1700',
                        PX4_GZ_WORLD='grassland_m6',PX4_GZ_MODEL_NAME='m6_1700',PX4_GZ_STANDALONE='1')
        self.env['PATH'] = str(build/'bin') + ':' + self.env.get('PATH','')
        gzlog = open(self.run_dir/'gazebo.log','w'); self.handles.append(gzlog)
        command = ['gz','sim','-r','-v','3',str(OUT/'grassland_m6.sdf')]
        if self.headless: command[2:2] = ['-s','--headless-rendering']
        else:
            gui_default=Path('/usr/share/gz/gz-sim8/gui/gui.config')
            if gui_default.exists():
                config=gui_default.read_text().replace('<camera_pose>-6 0 6 0 0.5 0</camera_pose>',
                    '<camera_pose>3 -4 2.8 0 0.4145068746 2.214297436</camera_pose>')
                # Use the same Gazebo partition as the scene; no ROS bridge needed.
                config += '''
<plugin filename="ImageDisplay" name="Down camera">
  <gz-gui>
    <title>Down camera - live</title>
    <property type="string" key="state">docked</property>
  </gz-gui>
  <topic>/m6_1700/down_camera</topic>
  <topic_picker>true</topic_picker>
</plugin>
'''
                (self.run_dir/'gui.config').write_text(config)
                command.extend(['--gui-config',str(self.run_dir/'gui.config')])
        self.gz = subprocess.Popen(command,cwd=OUT,env=self.env,stdout=gzlog,stderr=subprocess.STDOUT,start_new_session=True)
        self.processes.append(('gazebo',self.gz))
        # Wait for the world service rather than relying on a fixed render startup delay.
        deadline=time.monotonic()+60
        while time.monotonic()<deadline:
            if self.gz.poll() is not None: raise RuntimeError('Gazebo exited at startup: '+self.log('gazebo'))
            try:
                services=subprocess.run(['gz','service','-l'],env=self.env,capture_output=True,text=True,timeout=5).stdout
                if '/world/grassland_m6/scene/info' in services: break
            except subprocess.TimeoutExpired: pass
            time.sleep(.5)
        else: raise RuntimeError('Gazebo world did not become ready: '+self.log('gazebo'))
        pxlog = None
        if not console:
            pxlog = open(self.run_dir/'px4.log','w'); self.handles.append(pxlog)
        self.px4 = subprocess.Popen([str(binary),str(rootfs/'etc'),'-w',str(work),'-i',str(self.instance),
                                     '-s','etc/init.d-posix/rcS'],cwd=work,env=self.env,
                                    stdin=None if console else subprocess.PIPE,stdout=pxlog,
                                    stderr=None if console else subprocess.STDOUT,start_new_session=not console)
        self.processes.append(('px4',self.px4)); self.console=console
        return self

    def log(self,name):
        path=self.run_dir/f'{name}.log'
        return path.read_text(errors='replace') if path.exists() else ''

    def check_alive(self):
        for name,p in self.processes:
            if p.poll() is not None: raise RuntimeError(f'{name} exited unexpectedly ({p.returncode}):\n{self.log(name)[-6000:]}')

    def close(self):
        for name,p in reversed(self.processes):
            if p.poll() is None:
                try:
                    if name=='gazebo':
                        # Request orderly server shutdown before falling back to signals.
                        try:
                            subprocess.run(['gz','service','-s','/server_control','--reqtype','gz.msgs.ServerControl',
                                            '--reptype','gz.msgs.Boolean','--timeout','2000','--req','stop: true'],
                                           env=self.env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=4)
                            p.wait(timeout=8)
                            self.exit_codes[name]=p.returncode
                            continue
                        except subprocess.TimeoutExpired: pass
                    if name=='px4' and getattr(self,'console',False): p.send_signal(signal.SIGINT)
                    else: os.killpg(p.pid,signal.SIGINT)
                    p.wait(timeout=12)
                except subprocess.TimeoutExpired:
                    if name=='px4' and getattr(self,'console',False): p.kill()
                    else: os.killpg(p.pid,signal.SIGKILL)
                    try: p.wait(timeout=8)
                    except subprocess.TimeoutExpired: self.exit_codes[name]='kill-pending'; continue
                except ProcessLookupError: pass
            self.exit_codes[name]=p.returncode
        for f in self.handles: f.close()

    def cleanup(self):
        # Never release a profile or remove runtime scripts under a live child.
        if any(p.poll() is None for _,p in self.processes):
            raise RuntimeError('Refusing cleanup while simulation processes are still running')
        try:
            self.temp.cleanup()
        finally:
            if self.state_lock is not None:
                self.state_lock.close()
                self.state_lock = None


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headless',action='store_true',help='server only, still renders camera using EGL')
    parser.add_argument('--px4-root',default=str(ROOT))
    parser.add_argument('--virtual-rc',action='store_true')
    parser.add_argument('--rc-port',type=int,default=14600)
    parser.add_argument('--rc-bind',default='127.0.0.1')
    parser.add_argument('--instance',type=int,default=3)
    parser.add_argument('--qgc-host',default='auto',help='Windows IPv4 address; default detects WSL host')
    parser.add_argument('--qgc-port',type=int,default=14550)
    parser.add_argument('--no-qgc',action='store_true',help='isolated test without the Windows ground station')
    parser.add_argument('--no-console',action='store_true',help='write PX4 console to temporary log')
    parser.add_argument('--state-dir',type=Path,help='persistent PX4 work directory; default Tools/virtual_rc/runtime/<mode>/instance_<id>')
    parser.add_argument('--ephemeral',action='store_true',help='isolated disposable session; parameters and flight logs are not retained')
    args=parser.parse_args()
    if args.ephemeral and args.state_dir is not None:
        parser.error('--ephemeral and --state-dir cannot be used together')
    qgc_host=None if args.no_qgc else (detect_qgc_host() if args.qgc_host=='auto' else args.qgc_host)
    state_dir=None if args.ephemeral else (args.state_dir if args.state_dir is not None else Path(__file__).parent/'runtime'/('virtual_rc' if args.virtual_rc else 'normal')/f'instance_{args.instance}')
    sim=Simulation(args.px4_root,args.headless,args.instance,qgc_host,args.qgc_port,state_dir=state_dir,virtual_rc=args.virtual_rc,rc_port=args.rc_port,rc_bind=args.rc_bind)
    try:
        print('Starting M6-1700 stage 1. Ctrl+C to stop. PX4 console follows.',flush=True)
        print(f'Temporary logs: {sim.run_dir}',flush=True)
        if sim.state_dir is not None:
            print(f'Persistent PX4 data: {sim.state_dir}',flush=True)
            print(f'Parameters: {sim.work_dir/"parameters.bson"}; flight logs: {sim.work_dir/"log"}',flush=True)
            if not (sim.work_dir/'parameters.bson').exists() and not (sim.work_dir/'parameters_backup.bson').exists():
                print('First launch: checked attitude tuning is seeded; calibrate Radio in QGC, then param save.',flush=True)
        else:
            print('EPHEMERAL session: parameters and flight logs will be deleted on exit.',flush=True)
        print(f'Gazebo partition: {sim.env["GZ_PARTITION"]}; MAVLink API UDP: {14540+min(args.instance,9)}',flush=True)
        if qgc_host: print(f'QGC: PX4 UDP {18570+args.instance} -> {qgc_host}:{args.qgc_port}; system ID {args.instance+1}',flush=True)
        sim.start(console=not args.no_console)
        while all(p.poll() is None for _,p in sim.processes): time.sleep(.5)
        for name,p in sim.processes:
            if p.poll() not in (None,0): print(f'{name} exited with code {p.returncode}: {sim.log(name)[-2000:]}',flush=True)
    except KeyboardInterrupt: pass
    except Exception as exc: print(str(exc),flush=True); raise
    finally:
        sim.close()
        print(f'Process exit codes: {sim.exit_codes}',flush=True)
        if sim.state_dir is not None:
            logdir=sim.state_dir/'launch_logs'/time.strftime('%Y%m%d_%H%M%S')
            logdir.mkdir(parents=True,exist_ok=True)
            for name in ['px4','gazebo']:
                (logdir/f'{name}.log').write_text(sim.log(name))
            print(f'Launch logs saved: {logdir}',flush=True)
        sim.cleanup()
        if sim.state_dir is not None:
            print(f'PX4 parameters and flight logs retained: {sim.state_dir}',flush=True)


if __name__=='__main__': main()
