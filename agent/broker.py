"""Bounded file IPC. Workers never publish without rechecking the current ID."""
import json
import os
import re
import time
import threading
from concurrent.futures import ThreadPoolExecutor
from collections import OrderedDict
from pathlib import Path
from .core import normalize, ProviderError

DEFAULTS={"enabled":False,"delay_ms":450,"min_chars":8,"continuation":False,"model":"deepseek-flash","logging":False,"learning":False,"recompose":False,"adaptive_delay":True,"local_fast_path":True}

def atomic_text(path,text):
    tmp=path.with_suffix(path.suffix+".tmp")
    tmp.write_text(text,encoding="utf-8",newline="\n")
    os.replace(tmp,path)

def read_settings(root):
    data=dict(DEFAULTS)
    try:
        raw=json.loads((Path(root)/"settings.json").read_text(encoding="utf-8"))
        data["enabled"]=raw.get("enabled",False) is True
        data["continuation"]=raw.get("continuation",False) is True
        data["logging"]=raw.get("logging",False) is True
        data["learning"]=raw.get("learning",False) is True
        data['recompose']=raw.get('recompose',False) is True
        for key in ('adaptive_delay','local_fast_path'):data[key]=raw.get(key,True) is True
        data["delay_ms"]=max(200,min(2000,int(raw.get("delay_ms",450))))
        data["min_chars"]=max(2,min(80,int(raw.get("min_chars",8))))
    except (OSError,ValueError,TypeError,AttributeError,OverflowError): return dict(DEFAULTS)
    return data

def save_settings(root,data):
    root=Path(root);root.mkdir(parents=True,exist_ok=True)
    atomic_text(root/"settings.json",json.dumps(data,ensure_ascii=False,indent=2))
    valid=read_settings(root)
    # Native code reads the same small INI without a JSON dependency.
    atomic_text(root/"settings.ini","[ai]\n"+"\n".join(f"{k}={int(valid[k])}" for k in ("enabled","delay_ms","min_chars","continuation","adaptive_delay","local_fast_path"))+f"\n[logging]\nenabled={int(valid['logging'])}\n[learning]\nenabled={int(valid['learning'])}\nrecompose={int(valid['recompose'])}\n")

def eligible_input(request,threshold):
    key=normalize(request.get("input",""))
    if len(key)>=threshold:return True
    syllables=request.get("input_syllables",0);abbreviated=request.get("abbreviated_syllables",0)
    return threshold==8 and len(key)>=4 and type(syllables) is int and 4<=syllables<=240 and type(abbreviated) is int and 2<=abbreviated<=syllables

class Broker:
    def __init__(self,root,provider,settings=None):
        self.root=Path(root);self.ipc=self.root/"ipc";self.ipc.mkdir(parents=True,exist_ok=True)
        self.provider=provider;self.settings=settings or (lambda:read_settings(self.root))
        self.pool=ThreadPoolExecutor(max_workers=2,thread_name_prefix="flash")
        self.inflight={};self.done={};self.cache=OrderedDict();self.cancellations={};self.delivery={}
        self.status={"state":"ready","requests":0,"last_ms":None,"last_error":None,"pid":os.getpid()}
        self.last_status=0
    @staticmethod
    def _read(path):
        try:
            info=path.stat()
            if info.st_size>16384 or time.time()-info.st_mtime>20: return None
            raw=json.loads(path.read_text(encoding="utf-8"))
            if not isinstance(raw,dict) or raw.get("sensitive",False): return None
            if not isinstance(raw.get("id"),str) or not re.fullmatch(r"[A-Za-z0-9-]{1,80}",raw["id"]): return None
            if not isinstance(raw.get("context_id"),str) or not re.fullmatch(r"[A-Za-z0-9-]{1,80}",raw["context_id"]): return None
            if not normalize(raw.get("input","")): return None
            return raw
        except (OSError,ValueError,TypeError): return None
    def _work(self,request,continuation):
        start=time.monotonic()
        try: return self.provider.convert(request,continuation),None,int((time.monotonic()-start)*1000)
        except ProviderError as exc: return [],str(exc),int((time.monotonic()-start)*1000)
        except Exception: return [],"internal_error",int((time.monotonic()-start)*1000)
    def _publish(self,path,request,result,error=None):
        current=self._read(path)
        if not current or current["id"]!=request["id"] or current["context_id"]!=request["context_id"] or current["input"]!=request["input"] or not self.settings().get("enabled",False): return
        lines=[request["id"]]
        for item in result[:4]:
            text=item.get("text","");kind=item.get("kind","")
            if kind in ("AI","续写") and isinstance(text,str) and 0<len(text)<=160 and not any(ord(c)<32 for c in text): lines.append(kind+"\t"+text)
        if len(lines)==1:lines.append('STATUS\t'+(error if error in ('key_missing','key_unavailable','rate_limited','network_unavailable') else 'offline' if error else 'no_result'))
        try:atomic_text(path.with_suffix(".res"),"\n".join(lines)+"\n")
        except OSError:
            self.status['publish_retries']=self.status.get('publish_retries',0)+1
            return False
        return True
    @staticmethod
    def _key(request,continuation):
        hints=request.get("local_candidates",[])
        if not isinstance(hints,list):hints=[]
        return (request["context_id"],request["input"],tuple(x for x in hints[:5] if isinstance(x,str) and len(x)<=160),continuation)
    def tick(self):
        settings=self.settings();now=time.monotonic();continuation=bool(settings.get("continuation"))
        pending=[]
        for path in list(self.ipc.glob("*.req"))[:256]:
            if not re.fullmatch(r"[a-f0-9]{32}",path.stem):continue
            request=self._read(path)
            if not request or not settings.get("enabled",False) or not eligible_input(request,settings.get("min_chars",8)):continue
            try:stamp=path.stat().st_mtime_ns
            except OSError:continue
            pending.append((stamp,path,request,self._key(request,continuation)))
        pending.sort(key=lambda item:item[0],reverse=True);pending=pending[:64]
        active_keys={k for _,_,_,k in pending}
        for key,event in self.cancellations.items():
            if key not in active_keys:event.set()
        for key,(future,subscribers) in list(self.inflight.items()):
            if not future.done():continue
            result,error,ms=future.result();del self.inflight[key]
            cancelled=self.cancellations.pop(key).is_set()
            current=[(path,request) for _,path,request,k in pending if k==key]
            if not current or cancelled:
                self.status['obsolete']=self.status.get('obsolete',0)+1
                continue
            self.status.update(last_ms=ms,last_error=error,state="offline" if error else "ready")
            self.status['completed']=self.status.get('completed',0)+1
            if not error and not result:self.status['no_result']=self.status.get('no_result',0)+1
            if not error:
                self.cache[key]=(now,result)
                while len(self.cache)>64:self.cache.popitem(last=False)
            for path,request in current:
                self.delivery[path]=(request,key,result,error)
        for _,path,request,key in pending:
            if self.done.get(path)==(request['id'],key):continue
            delivery=self.delivery.get(path)
            if delivery:
                previous,previous_key,result,error=delivery
                if previous['id']==request['id'] and previous_key==key:
                    if self._publish(path,request,result,error):
                        self.done[path]=(request['id'],key);self.delivery.pop(path,None)
                    continue
                self.delivery.pop(path,None)
            cached=self.cache.get(key)
            if cached and now-cached[0]<60:
                if self._publish(path,request,cached[1]):self.done[path]=(request['id'],key)
                self.status['cache_hits']=self.status.get('cache_hits',0)+1
                self.status.update(last_error=None,last_ms=0,state='ready')
                continue
            identity=(path,request['id'])
            if key in self.inflight:
                subscribers=self.inflight[key][1]
                if identity not in subscribers:
                    if len(subscribers)<128:subscribers.add(identity)
                    self.status['coalesced']=self.status.get('coalesced',0)+1
                continue
            # No executor queue: at most two network requests. Superseded work
            # may finish, but cannot hold a newer input behind a per-path lock.
            if len(self.inflight)>=2:continue
            event=threading.Event();self.cancellations[key]=event
            work=dict(request,_cancelled=event.is_set)
            self.inflight[key]=(self.pool.submit(self._work,work,continuation),{identity})
            self.status['requests']+=1;self.status['state']='requesting'
        active={path for _,path,_,_ in pending}
        for path in list(self.done):
            if path not in active:self.done.pop(path,None)
        for path in list(self.delivery):
            if path not in active:self.delivery.pop(path,None)
        for path in list(self.ipc.iterdir())[:256]:
            try:
                if path.suffix in ('.req','.res','.tmp') and time.time()-path.stat().st_mtime>25:path.unlink(missing_ok=True)
            except OSError:pass
        for key,(stamp,_) in list(self.cache.items()):
            if now-stamp>60:self.cache.pop(key,None)
        if not self.inflight and self.status['state']=='requesting':self.status['state']='ready'
        if now-self.last_status>1:
            self.status['updated_at']=time.time()
            try:atomic_text(self.root/'status.json',json.dumps(self.status));self.last_status=now
            except OSError:pass
    def close(self):
        for event in self.cancellations.values():event.set()
        self.pool.shutdown(wait=True,cancel_futures=True)
        self.cache.clear()
