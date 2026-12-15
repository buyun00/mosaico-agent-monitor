"""One native LCD frame per request. No desktop APIs, network, or passive recording."""
from __future__ import annotations
import contextlib
from pathlib import Path
import re
import struct
import zlib
from transport import ProtocolError, ROOT, SHOT, SHOT_PART, SHOT_END

META=struct.Struct('<6I3H2B')
SIZE=480
BYTES=SIZE*SIZE*2
PAGES=('home','quota','usage','hardware')
DEFAULT=ROOT/'preview'

def unpack_pixels(data,codec):
    if codec==0 and len(data)==BYTES:return data
    if codec!=1 or len(data)%4:raise ProtocolError('Unknown LCD pixel format')
    out=bytearray()
    for count,word in struct.iter_unpack('<H2s',data):
        if not count or len(out)+count*2>BYTES:raise ProtocolError('Invalid LCD run')
        out+=word*count
    if len(out)!=BYTES:raise ProtocolError('Incomplete LCD frame')
    return out

def png_bytes(raw):
    """Encode wire-order RGB565 into a lossless 480x480 truecolor PNG."""
    if len(raw)!=BYTES:raise ValueError('Expected exactly 480 x 480 RGB565 pixels')
    def chunk(tag,payload):
        return struct.pack('>I',len(payload))+tag+payload+struct.pack('>I',zlib.crc32(tag+payload))
    rows=bytearray()
    for index,(word,) in enumerate(struct.iter_unpack('>H',raw)):
        if not index%SIZE:rows.append(0)
        r,g,b=word>>11,(word>>5)&63,word&31
        rows.extend(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)))
    ihdr=struct.pack('>IIBBBBB',SIZE,SIZE,8,2,0,0,0)
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',ihdr)+chunk(b'IDAT',zlib.compress(rows,4))+chunk(b'IEND',b'')

def save_png(raw,path):
    path=Path(path).resolve()
    if path.suffix.lower()!='.png':raise ValueError('Use a .png output path')
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(png_bytes(raw))
    return str(path)

def grab(link,gesture=()):
    if link.status.get('frame_api')!=1:raise ProtocolError('Install the frame-capable firmware first')
    if gesture:
        if len(gesture)!=5 or not all(0<=n<SIZE for n in gesture[:4]) or not 40<=gesture[4]<=1600:
            raise ValueError('Gesture needs four coordinates in 0..479 and a duration in 40..1600 ms')
    response=link.call(SHOT,struct.pack('<5H',*gesture) if gesture else b'',timeout=6)
    if len(response)<META.size:raise ProtocolError('Incomplete frame metadata')
    key,boot,seq,frame,ms,total,w,h,rotation,brightness,codec=META.unpack_from(response)
    report=response[META.size:].decode('utf-8','replace')
    block=bytearray()
    try:
        if (w,h)!=(SIZE,SIZE) or not 0<total<=BYTES:raise ProtocolError('Unexpected frame size')
        if boot!=link.status['boot'] or seq!=link.status['seq']:raise ProtocolError('Board or app changed')
        while len(block)<total:
            chunk=link.call(SHOT_PART,struct.pack('<II',key,len(block)))
            if not chunk or len(block)+len(chunk)>total:raise ProtocolError('Incomplete frame data')
            block+=chunk
    finally:
        with contextlib.suppress(OSError,ProtocolError):
            link.call(SHOT_END,struct.pack('<I',key))
    meta=dict(source='device',version=link.status['version'],boot=boot,seq=seq,frame=frame,ms=ms,
              rotation=rotation,brightness=brightness,report=report)
    return meta,unpack_pixels(block,codec)

def gesture_from(options):
    if options.tap:
        x,y=options.tap
        return (x,y,x,y,options.duration if options.duration is not None else 100)
    if options.swipe:return (*options.swipe,options.duration if options.duration is not None else 180)
    if options.duration is not None:raise ValueError('Use --duration with --tap or --swipe')
    return ()

def add_gestures(parser):
    action=parser.add_mutually_exclusive_group()
    action.add_argument('--tap',type=int,nargs=2,metavar=('X','Y'))
    action.add_argument('--swipe',type=int,nargs=4,metavar=('X0','Y0','X1','Y1'))
    parser.add_argument('--duration',type=int,metavar='MS')

def review(link,folder):
    """Use app-approved virtual gestures. Ignore physical controls and stay out of camera mode."""
    if link.status['app']!='Summon Bot':raise ProtocolError('review needs the four-page Summon Bot app')
    def position(meta):
        fields=dict(re.findall(r'\b([a-z]+)=(\d+)\b',meta['report']))
        page=int(fields.get('page','0'))
        if not 1<=page<=4 or fields.get('dim')=='1':raise ProtocolError('No visible Summon page')
        groups=1
        if page==2 and fields.get('online')=='1' and 'group' in fields:
            groups=max(1,min(7,(int(fields['tanks'])+2)//3))
        return page-1,max(1,int(fields.get('group','1'))),groups
    folder=Path(folder)
    folder.mkdir(parents=True,exist_ok=True)
    screenshots=[]
    tap=(240,210,240,210,80)
    item,raw=grab(link)
    start,start_group,_=position(item)
    for index in range(4):
        current=(start+index)%4
        page,group,total=position(item)
        if page!=current:raise ProtocolError('Navigation interrupted')
        for i in range(total):
            if i:
                item,raw=grab(link,tap)
                page,new_group,_=position(item)
                if page!=current or new_group!=group%total+1:raise ProtocolError('Quota page changed')
                group=new_group
            name=PAGES[current]+(f'-{group}' if group>1 else '')+'.png'
            screenshots.append((item,raw,folder/name))
        item,raw=grab(link,(396,230,84,230,160))
    if position(item)[0]!=start:raise ProtocolError('Navigation interrupted before returning to first page')
    if start==1:
        for _ in range(1,start_group):
            item,raw=grab(link,tap)
        if position(item)[0:2]!=(start,start_group):raise ProtocolError('Quota page changed during navigation')
    saved=[dict(**meta,path=save_png(pixels,filename)) for meta,pixels,filename in screenshots]
    return dict(pages=saved,restored_page=start+1)
