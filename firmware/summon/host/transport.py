"""Bounded, request/reply USB transport for the Summon Mosaico base."""
from __future__ import annotations
import contextlib
import json
import os
import re
import pathlib
import struct
import time
import serial
import serial.tools.list_ports

ROOT=pathlib.Path(__file__).resolve().parents[1]
_local=ROOT/'host'/'device.local'
DEVICE=(os.getenv('SUMMON_MOSAICO_USB') or (_local.read_text('utf-8-sig') if _local.exists() else '')).strip().upper()
HEAD=struct.Struct('<4sBBHI')
INFO,STATE,START,DATA,COMMIT,ACK,READ,REVERT,REBOOT,EVENT,ABORT,SAFE,RELOAD,LIST=range(1,15)

SHOT,SHOT_PART,SHOT_END=15,16,17

class ProtocolError(Exception):
    pass

class Link:
    def __init__(self,port):
        self.ser=serial.Serial(baudrate=921600,timeout=.45,write_timeout=4)
        self.ser.port=port
        self.ser.dtr=False
        self.ser.rts=False
        self.ser.open()
        self.counter=0
        try:
            self.ser.reset_input_buffer()
            self.status=self.info()
            if self.status.get('fw')!='summon-mosaico' or self.status.get('usb')!=DEVICE:
                raise ProtocolError('Device identity mismatch')
        except Exception:
            self.close()
            raise
    def close(self):
        self.ser.close()
    def exact(self,n,end):
        buf=bytearray()
        while len(buf)<n:
            buf+=self.ser.read(n-len(buf))
            if time.monotonic()>end:raise TimeoutError('No response from Summon USB')
        return bytes(buf)
    def call(self,op,data=b'',timeout=4):
        if len(data)>4096:raise ProtocolError('Frame > 4096')
        self.counter=(self.counter+1)&65535
        self.ser.write(HEAD.pack(b'SM01',op,0,self.counter,len(data))+data)
        end=time.monotonic()+timeout
        while True:
            magic=self.exact(4,end)
            while magic!=b'SM01':magic=magic[1:]+self.exact(1,end)
            _,tag,err,num,size=HEAD.unpack(magic+self.exact(HEAD.size-4,end))
            if size>4096:raise ProtocolError('Invalid response')
            payload=self.exact(size,end)
            if num!=self.counter or tag!=op:continue
            if err:raise ProtocolError(payload.decode('utf8','replace'))
            return payload
    def info(self):
        return json.loads(self.call(INFO,timeout=2))
    def upload(self,kind,file,name='',progress=None):
        path=pathlib.Path(file)
        size=path.stat().st_size
        maximum=(192*1024,8*1024*1024,self.status['capacity'])[kind-1]
        if not 0<size<=maximum:raise ProtocolError(f'Invalid size {size} for slot of {maximum}')
        if kind==3:
            with path.open('rb') as src:
                hdr=src.read(112)
            if hdr[:1]!=b'\xe9' or hdr[80:112].split(b'\0',1)[0]!=b'summon-mosaico':
                raise ProtocolError('Not a Summon Mosaico firmware image')
        self.call(START,struct.pack('<BI',kind,size)+name.encode('ascii'),timeout=10)
        at=0
        try:
            with path.open('rb') as src:
                # Keep each firmware chunk inside a single NOR erase sector.
                while chunk:=src.read(2048 if kind==3 else 4092):
                    new=struct.unpack('<I',self.call(DATA,struct.pack('<I',at)+chunk,timeout=6))[0]
                    if new!=at+len(chunk):raise ProtocolError('Unexpected offset')
                    at=new
                    if progress:progress(at,size)
            if at!=size:raise ProtocolError('Asset changed during upload')
            self.call(COMMIT,timeout=13)
        except Exception:
            with contextlib.suppress(Exception):self.call(ABORT,timeout=1)
            raise
    def download(self,name,dest):
        path=pathlib.Path(dest)
        with path.open('xb') as out:
            at=0
            while at<=8*1024*1024:
                chunk=self.call(READ,struct.pack('<I',at)+name.encode('ascii'))
                out.write(chunk)
                at+=len(chunk)
                if len(chunk)<4096:return at
        raise ProtocolError('Too large')
    def confirm(self,prior=None,timeout=13):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            s=self.info()
            if s['ready'] and s['frames']>=3 and s['storage']!='ram' and s['display'] and s['ms']-s['frame_ms']<2000:
                if prior and (s['boot']==prior['boot'] or s['slot']==prior['slot'] or not s['pending']):
                    raise ProtocolError('New OTA slot did not enter trial mode')
                if prior and (s.get('error') or (prior.get('script',-1)>=0 and s['script']!=prior['script'])):
                    raise ProtocolError('Lua startup failed in new firmware. Leaving unconfirmed for rollback.')
                self.call(ACK,struct.pack('<I',s['boot']))
                now=self.info()
                if now['pending']:raise ProtocolError('Confirmation failed')
                return now
            time.sleep(.25)
        raise ProtocolError('Board not ready: '+str(s))

def connect(timeout=12,skip_boot=None):
    if not re.fullmatch('SM-[0-9A-F]{12}',DEVICE):
        raise ProtocolError('Set SUMMON_MOSAICO_USB or host/device.local to your board USB serial (SM- and 12 hex digits).')
    end=time.monotonic()+timeout
    reason='Waiting for Summon USB'
    while time.monotonic()<end:
        for p in serial.tools.list_ports.comports():
            if (p.vid,p.pid)!=(0x303a,0x4001):continue
            if p.serial_number and p.serial_number.upper()!=DEVICE:continue
            try:
                link=Link(p.device)
                if skip_boot is not None and link.status['boot']==skip_boot:
                    link.close()
                    continue
                return link
            except (OSError,ProtocolError,ValueError) as exc:reason=str(exc)
        time.sleep(.22)
    raise TimeoutError(reason)
