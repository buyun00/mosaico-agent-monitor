"""Run one deterministic scene in the native renderer. No serial port or desktop input."""
from __future__ import annotations
import argparse
import json
import struct
import subprocess
from pathlib import Path
from frames import PAGES, ROOT, DEFAULT, add_gestures, gesture_from, save_png

SIM=ROOT/'sim'
EXE=SIM/'bin'/'summon-sim.exe'
SCENES=('idle','working','low','offline','empty','completed','live')

def add_parser(actions):
    p=actions.add_parser('sim',help='Run the actual Lua app and renderer offline on Windows')
    p.add_argument('--app',type=Path,default=ROOT/'lua'/'main.lua')
    p.add_argument('--scene',choices=SCENES,default='working')
    p.add_argument('--page',choices=(*PAGES,'all'),default='home')
    p.add_argument('--output',type=Path,help='Output PNG, or a directory when --page all')
    p.add_argument('--tilt',type=float,default=0.0)
    p.add_argument('--at',type=int,default=1800,help='Render time in milliseconds')
    p.add_argument('--events',type=Path,help='Optional JSON list of timed input records')
    p.add_argument('--snapshot',type=Path,help='Optional Summon snapshot JSON')
    add_gestures(p)

def ensure_engine():
    source=[SIM/'desktop.c',SIM/'build.ps1',*(ROOT/'main'/p for p in ('lua_api.h','render.inc','runtime.inc'))]
    if not EXE.exists() or max(p.stat().st_mtime for p in source)>EXE.stat().st_mtime:
        job=subprocess.run(['pwsh','-NoProfile','-File',str(SIM/'build.ps1')],capture_output=True,timeout=120)
        if job.returncode:
            raise ValueError((job.stdout+job.stderr).decode('utf8','replace')[-2000:])

def encode(data):
    return json.dumps(data,separators=(',',':'),ensure_ascii=False).encode('utf8')

def sample(scene):
    if scene=='live':
        from snapshot import Desktop
        return Desktop().snapshot(True)
    if scene=='offline':return dict(kind='summon',time='14:25',online=False)
    busy=scene in ('working','completed')
    return dict(kind='summon',time='14:25',online=True,running=busy,jobs=3 if busy else 0,
                group='桌面伴侣设计室' if busy else '',ideas=1,bots=6,tokens=1680340,cache=86.2,
                low=1.14,high=1.35,tanks=[] if scene=='empty' else [
                    dict(name='Codex',active=busy,percent=9 if scene=='low' else 78),
                    dict(name='DeepSeek',balance='¥37.0'),dict(name='Go',percent=44),
                    dict(name='Claude',percent=51,stale=True)])

def prepare(a,idx,payload):
    if not 0<=a.at<=120000 or not -1<=a.tilt<=1:raise ValueError('Use --at 0..120000 and --tilt -1..1')
    events=[]
    for i in range(idx):
        events.extend([dict(at=80+i*200,buttons={'ai':True}),dict(at=175+i*200,buttons={})])
    if a.scene=='completed' and not a.snapshot:
        events.append(dict(at=max(80,a.at-600),payload=encode(sample('idle')).decode()))
    if a.events:
        more=json.loads(a.events.read_text(encoding='utf-8-sig'))
        if not isinstance(more,list):raise ValueError('An events file must contain an array')
        for e in more:
            if not isinstance(e,dict) or type(e.get('at'))!=int or not 0<=e['at']<=a.at:
                raise ValueError('Each event needs a valid at time in milliseconds')
            if isinstance(e.get('payload'),dict):e['payload']=encode(e['payload']).decode()
        events+=more
    gesture=gesture_from(a)
    if gesture:
        x,y,u,v,ms=gesture
        if not all(0<=i<480 for i in gesture[:4]) or not 40<=ms<=1600:
            raise ValueError('Gesture outside screen or time range')
        start=a.at-ms-180
        if start<idx*200:raise ValueError('Increase --at to fit the gesture')
        for delta in [*range(0,ms,24),ms]:
            events.append(dict(at=start+delta,point=dict(x=round(x+(u-x)*delta/ms),y=round(y+(v-y)*delta/ms),strength=1)))
        events.append(dict(at=start+ms+70,release=True))
    if idx and a.at<idx*200:raise ValueError('Increase --at to allow page navigation')
    events.sort(key=lambda e:e['at'])
    return dict(until=a.at,events=events,payload=encode(payload).decode(),tilt=a.tilt)

def render(source,cfg):
    segments=[(SIM/'board.lua').read_bytes(),source,encode(cfg),(ROOT/'host'/'font.bin').read_bytes()]
    if len(segments[1])>192*1024 or len(segments[2])>65536:raise ValueError('Script or scene exceeds its memory limit')
    wire=struct.pack('<4I',*map(len,segments))+b''.join(segments)
    try:
        run=subprocess.run([str(EXE)],input=wire,capture_output=True,timeout=15,creationflags=subprocess.CREATE_NO_WINDOW)
    except subprocess.TimeoutExpired as exc:raise ValueError('Simulation time limit reached') from exc
    if run.returncode or len(run.stdout)<16:
        raise ValueError(run.stderr.decode('utf8','replace').strip() or f'Simulator exited {run.returncode}')
    length,frames,brightness,rotation=struct.unpack_from('<4I',run.stdout)
    text=run.stdout[16:16+length].decode('utf-8','replace')
    return dict(source='simulator',frames=frames,brightness=brightness,rotation=rotation,report=text),run.stdout[16+length:]

def simulate(options):
    ensure_engine()
    payload=json.loads(options.snapshot.read_text(encoding='utf-8-sig')) if options.snapshot else sample(options.scene)
    source=options.app.read_bytes()
    output=[]
    for idx,name in enumerate(PAGES):
        if options.page not in ('all',name):continue
        cfg=prepare(options,idx,payload)
        meta,raw=render(source,cfg)
        dest=options.output
        if options.page=='all':dest=(dest or DEFAULT/'sim')/(name+'.png')
        output.append(dict(**meta,scene='snapshot' if options.snapshot else options.scene,
                           path=save_png(raw,dest or DEFAULT/'sim'/(name+'.png'))))
    return output
