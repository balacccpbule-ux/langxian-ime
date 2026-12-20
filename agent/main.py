import argparse
import ctypes
import json
import os
import sys
import time
from pathlib import Path

if __package__ in (None,""):
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from agent.core import Lexicon,FlashProvider,ProviderError
from agent.broker import Broker,read_settings,save_settings,atomic_text
from agent.secrets import default_root,read_key,secure_directory,key_path,physical_path
from agent.activity_log import ActivityLog
from agent.preferences import Preferences

def lexicon_path():
    base=Path(__file__).resolve().parents[1]
    return base/"data"/"lexicon.tsv" if (base/"data"/"lexicon.tsv").exists() else base/"lexicon.tsv"

def make_provider():
    lexicon=Lexicon(lexicon_path())
    user=default_root()/"user.tsv"
    if user.exists(): lexicon.add_file(user)
    return FlashProvider(read_key,lexicon)

def write_startup_diagnostic(root,*,key_root=None):
    """Identify this run without logging credentials, input text or exceptions."""
    root=Path(root).resolve()
    try:
        state='readable' if read_key(key_root) else 'missing'
    except Exception:
        state='unreadable'
    atomic_text(root/'agent-startup.json',json.dumps({
        'pid':os.getpid(),'started_at':time.time(),'root':str(root),
        'physical_root':physical_path(root),'key_file':physical_path(key_path(key_root)),
        'key_state':state,
    },ensure_ascii=False))


def serve():
    kernel=ctypes.WinDLL("kernel32",use_last_error=True)
    kernel.CreateMutexW.argtypes=[ctypes.c_void_p,ctypes.c_bool,ctypes.c_wchar_p];kernel.CreateMutexW.restype=ctypes.c_void_p
    handle=kernel.CreateMutexW(None,False,"Local\\LangXianIME.Agent")
    if not handle or ctypes.get_last_error()==183: return
    root=default_root();secure_directory(root);secure_directory(root/"ipc",low_integrity=True)
    write_startup_diagnostic(root)
    save_settings(root,read_settings(root));(root/"stop.signal").unlink(missing_ok=True)
    secure_directory(root/"logs")
    broker=Broker(root,make_provider());user=root/"user.tsv";stamp=user.stat().st_mtime_ns if user.exists() else 0
    preferences=Preferences(root,broker.provider.lexicon,lambda:read_settings(root)["learning"])
    activity=ActivityLog(root,lambda:read_settings(root)["logging"],preferences)
    try:
        while not (root/"stop.signal").exists():
            current=user.stat().st_mtime_ns if user.exists() else 0
            if current!=stamp and not broker.inflight:
                # Replace provider only between requests, so deleted words cannot survive.
                broker.provider=make_provider();broker.cache.clear();stamp=current
                preferences.lexicon=broker.provider.lexicon;preferences.refresh()
            broker.tick();activity.tick();time.sleep(.075)
    finally:
        broker.close();(root/"stop.signal").unlink(missing_ok=True)
        kernel.CloseHandle.argtypes=[ctypes.c_void_p];kernel.CloseHandle(handle)

def validate(output):
    provider=make_provider()
    cases=[
        ("rare","langxian","狼筅"),
        ("sentence","jintianxiawuwoxiangqubowuguankanmingdaishiyongdelangxianranhouhuijiazhengliziliaoxieyipianxiangxidecanguanbiji","今天下午我想去博物馆看明代使用的狼筅然后回家整理资料写一篇详细的参观笔记"),
        ("ambiguity","shishi",None),
    ]
    records=[]
    for name,pinyin,expected in cases:
        start=time.perf_counter()
        try:
            result=provider.convert({"input":pinyin})
            records.append({"case":name,"input":pinyin,"elapsed_ms":round((time.perf_counter()-start)*1000),"candidates":result,"expected":expected,"expected_present":any("".join(c for c in r["text"] if '\u4e00'<=c<='\u9fff')==expected for r in result) if expected else bool(result)})
        except ProviderError as error: records.append({"case":name,"error":str(error),"expected_present":False})
    Path(output).write_text(json.dumps(records,ensure_ascii=False,indent=2),encoding="utf-8")
    print(json.dumps(records,ensure_ascii=False,indent=2))
    return all(r["expected_present"] for r in records)

def main():
    parser=argparse.ArgumentParser();parser.add_argument("--serve",action="store_true");parser.add_argument("--validate");parser.add_argument("--settings",action="store_true");parser.add_argument('--diagnose',metavar='JSON')
    args=parser.parse_args()
    if args.serve: serve()
    elif args.validate: return 0 if validate(args.validate) else 1
    elif args.diagnose:
        from agent.diagnostics import export
        export(default_root(),args.diagnose)
    else:
        from agent.settings_ui import run
        run()
    return 0

if __name__=="__main__": sys.exit(main())
