"""Read-only Summon desktop adapter. Session secrets and conversation bodies stay on the PC."""
import datetime
import json
import math
import os
from pathlib import Path
import re
import urllib.request
import time
import secrets
import hmac
import base64

class LocalOnly(urllib.request.HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs):
        raise ValueError('Redirect from local instance refused')

def deployment():
    root=os.getenv('SUMMON_DATA_ROOT')
    if not root:
        env=Path(os.getenv('SUMMON_REPO','D:/Relay-Bot'))/'.env'
        for line in env.read_text(encoding='utf-8-sig').splitlines():
            if line.startswith('SUMMON_DATA_ROOT='):
                root=line.partition('=')[2].strip().strip('\'"')
                break
    if not root:raise ValueError('Missing SUMMON_DATA_ROOT')
    cfg=json.loads((Path(root)/'config/deployment.json').read_text(encoding='utf-8-sig'))['web']
    if cfg['host']!='127.0.0.1' or cfg['port']!=8787:raise ValueError('Invalid local endpoint')
    return cfg['accessToken']

def numeric(v):
    return type(v) in (int,float) and math.isfinite(v)

def label(value,n):
    text=' '.join(str(value or '').split())
    text=re.sub(r'\S+@\S+','',text)
    return text[:n]

def summarize(tanks):
    result=[]
    for t in tanks[:20]:
        brand=label(t.get('brand') or t.get('shortLabel') or 'API',14)
        p=t.get('primaryPercent')
        balance=label(t.get('balanceLabel'),14)
        row={'name':brand,'stale':bool(t.get('stale') or t.get('status')=='error'),'active':bool(t.get('activeNow'))}
        if numeric(p):row['percent']=max(0,min(100,round(p)))
        elif balance:row['balance']=balance
        result.append(row)
    seen={}
    for row in result:
        k=row['name']
        seen[k]=seen.get(k,0)+1
        if seen[k]>1:row['name']=k+' '+str(seen[k])
    return sorted(result,key=lambda r:(not r['active'],r['stale']))

class Desktop:
    origin='http://127.0.0.1:8787'
    def __init__(self):
        self.open=urllib.request.build_opener(urllib.request.ProxyHandler({}),LocalOnly()).open
        self.auth=None
        self.extra={}
        self.stamp=0
        self.busy=False
    def get(self,path,headers=None):
        req=urllib.request.Request(self.origin+path,headers=headers if headers is not None else self.auth)
        with self.open(req,timeout=3.5) as r:return json.load(r)
    def login(self):
        token=deployment()
        nonce=secrets.token_urlsafe(32)
        expected=base64.urlsafe_b64encode(hmac.digest(token.encode(),b'summon-instance-probe:'+nonce.encode(),'sha256')).rstrip(b'=')
        response=self.get('/auth/instance?challenge='+nonce,{})
        if not hmac.compare_digest(expected,response.get('proof','').encode()):
            raise ValueError('Local instance proof rejected')
        header={'Authorization':'Bearer '+token}
        header['X-Summon-Protocol']=str(self.get('/api/bootstrap',header)['protocolVersion'])
        self.auth=header
    def snapshot(self,force=False):
        out={'kind':'summon','time':datetime.datetime.now().strftime('%H:%M'),'online':False}
        try:
            if not self.auth:self.login()
            act=self.get('/api/runtime/activity')
            running=bool(act.get('running'))
            rooms=act.get('active_rooms') or []
            out.update(online=True,running=running,jobs=int(act.get('active_executions') or 0),
                       group=label(rooms[0].get('name'),18) if rooms else '')
            ts=time.monotonic()
            if force or ts-self.stamp>25 or self.busy!=running:
                self.busy=running
                try:
                    st=self.get('/api/state')
                    tanks=summarize(st['modelSettings'].get('tanks') or [])
                    ideas=len(st.get('openIdeas') or [])
                    self.extra={'tanks':tanks,'ideas':ideas,'bots':len(st.get('bots') or [])}
                    self.stamp=ts
                except (OSError,ValueError,KeyError,TypeError):
                    self.extra={}
                    self.stamp=ts-18
                try:
                    usage=self.get('/api/usage?period=today&limit=1')['totals']
                    if numeric(usage.get('totalTokens')):self.extra['tokens']=usage['totalTokens']
                    if numeric(usage.get('cacheHitRate')):self.extra['cache']=round(100*usage['cacheHitRate'],1)
                    if usage.get('pricedCalls') and numeric(usage.get('costMin')) and numeric(usage.get('costMax')):
                        self.extra.update(low=round(usage['costMin'],3),high=round(usage['costMax'],3))
                except (OSError,ValueError,KeyError,TypeError):
                    pass
            out.update(self.extra)
        except (OSError,ValueError,KeyError,TypeError):
            self.auth=None;self.stamp=0
        return out
    def payload(self,force=False):
        return json.dumps(self.snapshot(force),ensure_ascii=False,separators=(',',':')).encode('utf8')
