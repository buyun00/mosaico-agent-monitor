"""Summon USB management. The bridge yields the serial port to every manual operation."""
import argparse,contextlib,sys,json,time,os,pathlib,msvcrt
from transport import *
from snapshot import Desktop

@contextlib.contextmanager
def exclusive(seconds=12):
    path=ROOT/'host'/'usb.lock'
    end=time.monotonic()+seconds
    with path.open('a+b') as f:
        f.seek(0)
        while True:
            try:
                msvcrt.locking(f.fileno(),msvcrt.LK_NBLCK,1)
                break
            except OSError:
                if time.monotonic()>=end:raise TimeoutError('USB in use')
                time.sleep(.12)
        try:yield
        finally:
            f.seek(0)
            msvcrt.locking(f.fileno(),msvcrt.LK_UNLCK,1)

def display(j):
    print(json.dumps(j,ensure_ascii=False,indent=2),flush=True)

def send_state(link,data):
    link.call(STATE,data)
    refresh=False
    for _ in range(8):
        msg=link.call(EVENT)
        if not msg:break
        if msg==b'refresh':refresh=True
    return refresh

def bridge():
    # No listener, no login items, no writes to Summon. The next refresh follows any manual install.
    lock=ROOT/'host'/'bridge.lock'
    with lock.open('a+b') as singleton:
        singleton.seek(0)
        try:msvcrt.locking(singleton.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:return
        stop=ROOT/'host'/'bridge.stop'
        stop.unlink(missing_ok=True)
        desk=Desktop()
        refresh=True
        while not stop.exists():
            try:
                if not any((p.vid,p.pid)==(0x303a,0x4001) for p in serial.tools.list_ports.comports()):
                    time.sleep(3);continue
                payload=desk.payload(refresh)
                with exclusive(.1),contextlib.closing(connect(1.5)) as link:
                    if not link.status['pending'] and link.status['ready'] and link.status.get('app')=='Summon Bot':
                        refresh=send_state(link,payload)
            except (OSError,ProtocolError,ValueError):
                refresh=True
            time.sleep(2.0)
        stop.unlink(missing_ok=True)

def main():
    from frames import grab,save_png,review,add_gestures,gesture_from,DEFAULT
    cli=argparse.ArgumentParser()
    actions=cli.add_subparsers(dest='action',required=True)
    for k in ['info','bridge','sync','rollback','reload','safe','restart','confirm','event','ls']:
        actions.add_parser(k)
    for k in ['push','put','ota','send']:
        p=actions.add_parser(k)
        if k=='send':p.add_argument('text')
        elif k=='put':
            p.add_argument('file');p.add_argument('name',nargs='?')
        else:p.add_argument('file',nargs='?',default=ROOT/('lua/main.lua' if k=='push' else 'build/summon-mosaico.bin'))
    p=actions.add_parser('get');p.add_argument('name');p.add_argument('destination')
    shot=actions.add_parser('shot',help='Read one frame presented by the physical LCD controller')
    shot.add_argument('output',nargs='?',default=DEFAULT/'device.png')
    add_gestures(shot)
    batch=actions.add_parser('review',help='Capture all four Summon pages and return to the starting page')
    batch.add_argument('folder',nargs='?',default=DEFAULT/'device')
    import simulate
    simulate.add_parser(actions)
    a=cli.parse_args()
    op=a.action
    if op=='sim':return display(simulate.simulate(a))
    if op=='bridge':return bridge()
    with exclusive(),contextlib.closing(connect()) as link:
        s=link.status
        if op=='shot':
            metadata,raw=grab(link,gesture_from(a))
            return display(dict(**metadata,path=save_png(raw,a.output)))
        if op=='review':return display(review(link,a.folder))
        if op=='info':return display(dict(port=link.ser.port,**s))
        if op=='confirm':return display(link.confirm())
        if op=='event':return print(link.call(EVENT).decode('utf8','replace'))
        if op=='ls':
            skip=0
            while True:
                names=link.call(LIST,struct.pack('<I',skip)).decode('ascii').splitlines()
                if not names:break
                print(*names,sep='\n')
                skip+=len(names)
            return
        if op=='get':return print(link.download(a.name,a.destination),'bytes')
        if op=='sync':
            payload=Desktop().payload(True)
            data=json.loads(payload)
            send_state(link,payload)
            return display({'online':data['online'],'tanks':len(data.get('tanks',[])),
                            'usage':'tokens' in data,'activity':'running' in data,'received':link.info()['received']})
        if op=='send':link.call(STATE,a.text.encode());return
        if op=='put':
            name=a.name or pathlib.Path(a.file).name
            link.upload(2,a.file,name)
            return print('Stored',name)
        if op=='ota':
            link.upload(3,a.file)
            link.close()
            with contextlib.closing(connect(14,s['boot'])) as updated:
                return display(updated.confirm(prior=s,timeout=12))
        if op=='restart':
            link.call(REBOOT)
            link.close()
            with contextlib.closing(connect(18,s['boot'])) as updated:return display(updated.info())
        if op=='push':link.upload(1,a.file)
        else:link.call({'rollback':REVERT,'safe':SAFE,'reload':RELOAD}[op],timeout=12)
        status=link.info()
        if not status['ready'] or status['error']:raise ProtocolError(status['error'] or 'Lua failed to start')
        display({k:status[k] for k in ('app','script','seq','boot','frames','storage')})

if __name__=='__main__':
    try:main()
    except (OSError,ValueError,ProtocolError) as exc:
        print(f'{type(exc).__name__}: {exc}',file=sys.stderr)
        sys.exit(1)
