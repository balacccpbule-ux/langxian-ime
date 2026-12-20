"""Offline, non-destructive merging of legacy IME stores. Originals are retained."""
import argparse
from contextlib import closing
import json
import os
from pathlib import Path
import shutil
import sqlite3
import time
import uuid
from .data_paths import default_root,legacy_roots
from .secrets import secure_directory,physical_path

SCHEMA='''CREATE TABLE IF NOT EXISTS preferences(input TEXT,text TEXT,count INTEGER,reading TEXT,last REAL,PRIMARY KEY(input,text));
CREATE TABLE IF NOT EXISTS pins(input TEXT PRIMARY KEY,text TEXT);
CREATE TABLE IF NOT EXISTS forgotten(input TEXT,text TEXT,before REAL,PRIMARY KEY(input,text));
CREATE TABLE IF NOT EXISTS seen(id TEXT PRIMARY KEY,session TEXT,sequence INTEGER,time REAL,UNIQUE(session,sequence));'''
SKIP={'migration-backups','ipc','__pycache__','memory-actions','migration.json','stop.signal'}

def snapshot(source,target):
    target.mkdir(parents=True)
    for item in source.iterdir():
        if item.name=='ipc' and item.is_dir():
            for event in item.glob('*.event'):
                if event.is_file() and not event.is_symlink() and len(event.stem)==32 and all(c in '0123456789abcdef' for c in event.stem):
                    (target/'ipc').mkdir(exist_ok=True);shutil.copy2(event,target/'ipc'/event.name)
        if item.name in SKIP or item.name.startswith('migration-staging-') or item.is_symlink():continue
        if item.name in ('preferences.sqlite3-wal','preferences.sqlite3-shm','preferences.sqlite3-journal'):continue
        out=target/item.name
        if item.name=='preferences.sqlite3':
            with closing(sqlite3.connect(item.as_uri()+'?mode=ro',uri=True)) as db,closing(sqlite3.connect(out)) as backup:
                if db.execute('pragma quick_check').fetchone()[0]!='ok':raise sqlite3.DatabaseError('memory integrity check failed')
                db.backup(backup)
        elif item.is_dir():shutil.copytree(item,out,symlinks=True)
        else:shutil.copy2(item,out)

def merge_database(stage,snapshots):
    with closing(sqlite3.connect(stage/'preferences.sqlite3')) as db,db:
        db.executescript(SCHEMA)
        for source in reversed(snapshots): # source 0 (current canonical) wins pin conflicts
            path=source/'preferences.sqlite3'
            if not path.exists():continue
            with closing(sqlite3.connect(path.as_uri()+'?mode=ro',uri=True)) as old:
                names={r[0] for r in old.execute('select name from sqlite_master where type="table"')}
                for raw,text,count,reading,last in old.execute('select input,text,count,reading,last from preferences'):
                    db.execute('''INSERT INTO preferences(input,text,count,reading,last) VALUES (?,?,?,?,?)
                        ON CONFLICT(input,text) DO UPDATE SET count=max(preferences.count,excluded.count),
                        reading=CASE WHEN excluded.last>preferences.last THEN excluded.reading ELSE preferences.reading END,
                        last=max(preferences.last,excluded.last)''',(raw,text,count,reading,last))
                if 'forgotten' in names:
                    for row in old.execute('select * from forgotten'):
                        db.execute('INSERT INTO forgotten VALUES (?,?,?) ON CONFLICT(input,text) DO UPDATE SET before=max(forgotten.before,excluded.before)',row)
                if 'pins' in names:
                    db.executemany('INSERT INTO pins VALUES (?,?) ON CONFLICT(input) DO UPDATE SET text=excluded.text',old.execute('select * from pins'))
                if 'seen' in names:db.executemany('INSERT OR IGNORE INTO seen VALUES (?,?,?,?)',old.execute('select * from seen'))
        removed=db.execute('DELETE FROM preferences WHERE EXISTS(SELECT 1 FROM forgotten f WHERE f.input=preferences.input AND f.text=preferences.text AND f.before>=preferences.last)').rowcount
        db.execute('DELETE FROM pins WHERE NOT EXISTS(SELECT 1 FROM preferences p WHERE p.input=pins.input AND p.text=pins.text)')
        return {'preferences':db.execute('select count(*) from preferences').fetchone()[0],'forgotten_suppressed':removed}

def migrate(destination,sources):
    destination=Path(destination).absolute();secure_directory(destination)
    marker=destination/'migration.json'
    if marker.exists():return json.loads(marker.read_text('utf-8'))
    unique=[];seen={physical_path(destination).lower()}
    for root in sources:
        root=Path(root).absolute()
        if not root.is_dir():continue
        identity=physical_path(root).lower()
        if identity not in seen:unique.append(root);seen.add(identity)
    token=time.strftime('%Y%m%d-%H%M%S')+'-'+uuid.uuid4().hex[:8]
    backup=destination/'migration-backups'/('data-'+token);secure_directory(backup)
    snapshots=[]
    # Back up every active file first. A corrupt source aborts before publication.
    snapshot(destination,backup/'canonical');snapshots.append(backup/'canonical')
    for index,root in enumerate(unique):
        snap=backup/f'source-{index}';snapshot(root,snap);snapshots.append(snap)
    stage=destination/('migration-staging-'+token);stage.mkdir()
    conflicts=[]
    for source in snapshots:
        for path in source.rglob('*'):
            if not path.is_file() or path.is_symlink():continue
            relative=path.relative_to(source)
            if relative.parts[0] in ('secrets','logs') or path.name=='user.tsv' or path.suffix in ('.signal','.tmp'):continue
            if path.name in ('status.json','agent-startup.json','preferences.tsv'):continue
            target=stage/relative
            if target.exists():
                if target.read_bytes()!=path.read_bytes():conflicts.append(str(relative))
                continue
            target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(path,target)
    words=[];wordset=set()
    for source in snapshots:
        path=source/'user.tsv'
        if not path.exists():continue
        for line in path.read_text('utf-8-sig').splitlines():
            if line not in wordset:words.append(line);wordset.add(line)
    if words:(stage/'user.tsv').write_text('\n'.join(words)+'\n',encoding='utf-8')
    counts=merge_database(stage,snapshots)
    # Keep historical logs as named imports; original archives remain untouched.
    for index,source in enumerate(snapshots):
        logs=source/'logs'
        if logs.exists():shutil.copytree(logs,stage/'logs'/f'imported-{index}',symlinks=True)
    report={'version':1,'completed_at':time.time(),'destination':str(destination),'physical_root':physical_path(destination),
        'sources':[str(p) for p in unique],'backup':str(backup),'counts':counts,'word_lines':len(words),'conflict_files':sorted(set(conflicts))}
    # Writers are stopped by the installer. Re-running an interrupted migration
    # merges by max, not sum; marker is published only after all data is present.
    for path in stage.rglob('*'):
        if path.is_file():
            target=destination/path.relative_to(stage);target.parent.mkdir(parents=True,exist_ok=True);os.replace(path,target)
    temporary=marker.with_suffix('.tmp')
    temporary.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    os.replace(temporary,marker)
    return report

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--destination');args=parser.parse_args()
    print(json.dumps(migrate(args.destination or default_root(),list(legacy_roots())),ensure_ascii=False))
