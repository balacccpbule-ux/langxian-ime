"""Read-only diagnostics: counts and health only, never input text or credentials."""
import json
import sqlite3
import time
import math
from pathlib import Path
from contextlib import closing
from .broker import read_settings

def collect(root):
    root=Path(root)
    def read(name):
        try:
            path=root/name
            if path.stat().st_size>65536:return {}
            value=json.loads(path.read_text('utf-8-sig'))
            return value if isinstance(value,dict) else {}
        except (OSError,ValueError):return {}
    installed=read('install.json');status=read('status.json');stamp=status.get('updated_at')
    age=max(0,time.time()-stamp) if type(stamp) in (int,float) and math.isfinite(stamp) and stamp<=time.time()+5 else None
    report={'format':1,'version':installed.get('version') if isinstance(installed.get('version'),str) else None,
            'heartbeat_age_seconds':round(age,1) if age is not None else None,
            'broker_live':age is not None and age<5,
            'key_file_present':(root/'secrets/deepseek-key.dpapi').is_file(),
            'settings':read_settings(root),'counters':{},'memory':{}}
    for name in ('requests','completed','obsolete','cache_hits','coalesced','no_result','publish_retries','last_ms'):
        if type(status.get(name)) in (int,float):report['counters'][name]=status[name]
    allowed={'key_missing','key_unavailable','network_unavailable','rate_limited','http_error','internal_error','invalid_response','response_too_large','request_cancelled'}
    error=status.get('last_error');report['last_error']=error if isinstance(error,str) and error in allowed else None
    path=root/'preferences.sqlite3'
    if path.exists():
        try:
            with closing(sqlite3.connect(path.resolve().as_uri()+'?mode=ro',uri=True,timeout=2)) as db:
                report['memory']['integrity']=db.execute('PRAGMA quick_check').fetchone()[0]=='ok'
                for table in ('preferences','pins','forgotten','learning_state','learning_history'):
                    report['memory'][table]=db.execute('SELECT count(*) FROM '+table).fetchone()[0]
        except sqlite3.Error:report['memory']['error']='database_unavailable'
    report['pending_requests']=sum(1 for _ in (root/'ipc').glob('*.req'))
    return report

def export(root,path):
    report=collect(root)
    Path(path).write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    return report
