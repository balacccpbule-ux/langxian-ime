"""Local explicit-choice preferences, separate from the bounded raw activity log.

Only the broker writes the database. Native processes read an atomic projection.
Canonical pronunciation is revalidated at startup and on every chosen commit;
old broad nasal preferences therefore cannot restore a forbidden reading.
"""
import csv
import json
import os
import sqlite3
import threading
import time
import uuid
from contextlib import contextmanager
from pathlib import Path
from .core import normalize

RULE='in-ing-v3'
MAX_PREFERENCES=10000
MAX_SEEN=50000
SOURCES=frozenset({'candidate','rime','personal','memory','ai'})

class Preferences:
    def __init__(self,root,lexicon,enabled):
        self.root=Path(root);self.root.mkdir(parents=True,exist_ok=True)
        self.lexicon=lexicon;self.enabled=enabled;self.lock=threading.RLock()
        with self._database() as db:
            db.execute('CREATE TABLE IF NOT EXISTS preferences (input TEXT,text TEXT,count INTEGER,reading TEXT,last REAL,PRIMARY KEY(input,text))')
            db.execute('CREATE TABLE IF NOT EXISTS seen (id TEXT PRIMARY KEY,session TEXT,sequence INTEGER,time REAL,UNIQUE(session,sequence))')
            db.execute('CREATE TABLE IF NOT EXISTS pins (input TEXT PRIMARY KEY,text TEXT)')
            db.execute('CREATE TABLE IF NOT EXISTS forgotten (input TEXT,text TEXT,before REAL,PRIMARY KEY(input,text))')
            db.execute('CREATE INDEX IF NOT EXISTS preference_recency ON preferences(input,last DESC)')
            db.execute('CREATE TABLE IF NOT EXISTS learning_state(input TEXT,text TEXT,confirmed INTEGER,PRIMARY KEY(input,text))')
            db.execute('INSERT OR IGNORE INTO learning_state SELECT input,text,1 FROM preferences')
            db.execute('CREATE TABLE IF NOT EXISTS learning_history(id INTEGER PRIMARY KEY,event_id TEXT UNIQUE,input TEXT,text TEXT,before_row TEXT,before_state TEXT,after_last REAL,undone INTEGER DEFAULT 0,source_time REAL)')
        self.refresh()
    @contextmanager
    def _database(self):
        db=sqlite3.connect(self.root/'preferences.sqlite3',timeout=5)
        try:
            with db:yield db
        finally:db.close()
    def _snapshot(self,db):
        lines=['# '+RULE+'\n']
        states={(r,t):c for r,t,c in db.execute('SELECT * FROM learning_state')}
        for raw,text,count,reading,last,priority in self._rows(db):
            tokens=self.lexicon.pronunciation(raw,text)
            if tokens and 0<count<=255:
                confirmed=states.get((raw,text),1);expires=0 if confirmed else int(last+300)
                lines.append(f'{normalize(raw)}\t{text}\t{count}\t{" ".join(tokens)}\t{priority}\t{expires}\t{confirmed}\n')
        return ''.join(lines)
    @staticmethod
    def _rows(db):
        has_state=db.execute("SELECT 1 FROM sqlite_master WHERE name='learning_state'").fetchone()
        eligible="AND NOT EXISTS(SELECT 1 FROM learning_state s WHERE s.input=q.input AND s.text=q.text AND s.confirmed=0)" if has_state else ''
        return db.execute(f'''SELECT p.*,CASE WHEN pin.text=p.text THEN 2
            WHEN p.rowid=(SELECT q.rowid FROM preferences q WHERE q.input=p.input {eligible} ORDER BY q.last DESC,q.rowid DESC LIMIT 1) THEN 1 ELSE 0 END AS priority
            FROM preferences p LEFT JOIN pins pin ON pin.input=p.input
            ORDER BY priority DESC,p.count DESC,p.last DESC,p.input,p.text LIMIT ?''',(MAX_PREFERENCES,))
    def _publish(self,db):
        target=self.root/'preferences.tsv'
        tmp=self.root/('preferences-'+uuid.uuid4().hex+'.tmp')
        try:
            tmp.write_text(self._snapshot(db),encoding='utf-8',newline='\n')
            for attempt in range(5):
                try:os.replace(tmp,target);break
                except PermissionError:
                    if attempt==4:raise
                    time.sleep(.02)
        finally:tmp.unlink(missing_ok=True)
    def snapshot(self):
        with self.lock,self._database() as db:return self._snapshot(db)
    def refresh(self):
        with self.lock,self._database() as db:
            db.execute('BEGIN IMMEDIATE');self._publish(db)
    def accept(self,record,append=None,created_at=None):
        """Deduplicate validated events; learn only an explicit Chinese selection."""
        if not record or not record.get('event_id'):return False
        with self.lock,self._database() as db:
            db.execute('BEGIN IMMEDIATE')
            added=db.execute('INSERT OR IGNORE INTO seen VALUES (?,?,?,?)',
                (record['event_id'],record['session'],record.get('sequence'),time.time())).rowcount
            if not added:return False
            db.execute('DELETE FROM seen WHERE time<?',(time.time()-7*86400,))
            db.execute('DELETE FROM seen WHERE id IN (SELECT id FROM seen ORDER BY time DESC LIMIT -1 OFFSET ?)',(MAX_SEEN,))
            if append:append(record)
            raw=record.get('input','');text=record.get('selected','');position=record.get('position',0)
            choices=record.get('candidates',[])
            eligible=(bool(self.enabled()) and record.get('action')=='commit' and record.get('source') in SOURCES
                and type(position) is int and 1<=position<=len(choices) and choices[position-1]==text)
            tokens=self.lexicon.pronunciation(raw,text) if eligible else None
            if record.get('action')=='recompose' and record.get('source')=='recompose' and self.enabled():
                from .broker import read_settings
                from .recomposition import recover
                learned=recover(self.lexicon,record.get('fragments',[]),text) if read_settings(self.root).get('recompose',False) else None
                if learned:raw,tokens=learned
            forgotten=db.execute('SELECT before FROM forgotten WHERE input=? AND text=?',(normalize(raw),text)).fetchone()
            if forgotten and created_at is not None and created_at<=forgotten[0]:tokens=None
            if tokens:
                raw=normalize(raw);now=time.time()
                before=db.execute('SELECT * FROM preferences WHERE input=? AND text=?',(raw,text)).fetchone()
                state=db.execute('SELECT * FROM learning_state WHERE input=? AND text=?',(raw,text)).fetchone()
                expired=bool(before and state and not state[2] and now-before[4]>=300)
                db.execute('INSERT INTO preferences VALUES (?,?,1,?,?) ON CONFLICT(input,text) DO UPDATE SET count=min(count+1,255),reading=excluded.reading,last=excluded.last',
                    (raw,text,' '.join(tokens),now))
                if expired:db.execute('UPDATE preferences SET count=1 WHERE input=? AND text=?',(raw,text))
                confirmed=bool(record.get('explicit',True) or (state and state[2]) or (before and not expired))
                db.execute('INSERT INTO learning_state VALUES (?,?,?) ON CONFLICT(input,text) DO UPDATE SET confirmed=excluded.confirmed',(raw,text,int(confirmed)))
                db.execute('INSERT INTO learning_history(event_id,input,text,before_row,before_state,after_last,source_time) VALUES (?,?,?,?,?,?,?)',
                    (record['event_id'],raw,text,json.dumps(before,ensure_ascii=False),json.dumps(state,ensure_ascii=False),now,created_at if created_at is not None else now))
                db.execute('DELETE FROM learning_history WHERE id IN (SELECT id FROM learning_history ORDER BY id DESC LIMIT -1 OFFSET 100)')
                db.execute('DELETE FROM preferences WHERE rowid IN (SELECT rowid FROM preferences ORDER BY last DESC LIMIT -1 OFFSET ?)',(MAX_PREFERENCES,))
                self._publish(db)
            return True
    def manage(self,action,raw,text,cutoff=None):
        raw=normalize(raw)
        if action=='undo':
            if raw:
                with self.lock,self._database() as db:
                    if not db.execute('SELECT 1 FROM preferences WHERE input=? AND text=?',(raw,text)).fetchone():
                        aliases=self._canonical_aliases(db,raw,text)
                        if len(aliases)==1:raw=aliases[0]
            return self.undo(raw,text,cutoff)
        if action not in ('pin','unpin','forget') or not raw or not isinstance(text,str) or not 0<len(text)<=120:raise ValueError('invalid memory action')
        with self.lock,self._database() as db:
            db.execute('BEGIN IMMEDIATE')
            if action=='pin':
                reading=self.lexicon.pronunciation(raw,text)
                if not reading:raise ValueError('unknown choice')
                db.execute('INSERT OR IGNORE INTO preferences VALUES (?,?,1,?,?)',(raw,text,' '.join(reading),time.time()))
                db.execute('INSERT INTO learning_state VALUES (?,?,1) ON CONFLICT(input,text) DO UPDATE SET confirmed=1',(raw,text))
                db.execute('INSERT INTO pins VALUES (?,?) ON CONFLICT(input) DO UPDATE SET text=excluded.text',(raw,text))
            else:
                for key in dict.fromkeys([raw]+self._canonical_aliases(db,raw,text)):
                    db.execute('DELETE FROM pins WHERE input=? AND text=?',(key,text))
                    if action=='forget':
                        db.execute('DELETE FROM preferences WHERE input=? AND text=?',(key,text))
                        db.execute('DELETE FROM learning_state WHERE input=? AND text=?',(key,text))
                        db.execute('INSERT INTO forgotten VALUES (?,?,?) ON CONFLICT(input,text) DO UPDATE SET before=excluded.before',(key,text,time.time() if cutoff is None else cutoff))
                    db.execute('UPDATE learning_history SET undone=1 WHERE input=? AND text=?',(key,text))
            db.execute('UPDATE learning_history SET undone=1 WHERE input=? AND text=?',(raw,text))
            self._publish(db)
            return True
    @staticmethod
    def _canonical_aliases(db,raw,text):
        from .spelling import matching_ends
        result=[]
        for key,reading in db.execute('SELECT input,reading FROM preferences WHERE text=?',(text,)):
            tokens=tuple(reading.split())
            if key==''.join(tokens) and len(raw) in matching_ends(raw,0,tokens):result.append(key)
        return result
    def undo(self,raw='',text='',cutoff=None):
        with self.lock,self._database() as db:
            db.execute('BEGIN IMMEDIATE')
            row=db.execute('SELECT id,input,text,before_row,before_state,after_last FROM learning_history WHERE undone=0 '+
                ('AND input=? AND text=? ' if raw else '')+('AND source_time<=? ' if cutoff is not None else '')+'ORDER BY id DESC LIMIT 1',((raw,text) if raw else ())+((cutoff,) if cutoff is not None else ())).fetchone()
            if not row:return False
            identity,raw,text,previous,state,last=row
            current=db.execute('SELECT last FROM preferences WHERE input=? AND text=?',(raw,text)).fetchone()
            db.execute('UPDATE learning_history SET undone=1 WHERE id=?',(identity,))
            if not current or current[0]!=last:return False
            before=json.loads(previous);old_state=json.loads(state)
            db.execute('DELETE FROM preferences WHERE input=? AND text=?',(raw,text))
            db.execute('DELETE FROM learning_state WHERE input=? AND text=?',(raw,text))
            if before:db.execute('INSERT INTO preferences VALUES (?,?,?,?,?)',before)
            if old_state:db.execute('INSERT INTO learning_state VALUES (?,?,?)',old_state)
            self._publish(db);return True
    def tick(self):
        commands=self.root/'memory-actions'
        for path in sorted(commands.glob('*.json'),key=lambda p:p.stat().st_mtime_ns)[:128]:
            try:
                if path.stat().st_size>4096:raise ValueError('oversized action')
                command=json.loads(path.read_text('utf-8'))
                if command.get('action')=='undo' and any(len(event.stem)==32 and all(c in '0123456789abcdef' for c in event.stem) and event.stat().st_mtime<=path.stat().st_mtime for event in (self.root/'ipc').glob('*.event')):continue
                self.manage(command['action'],command['input'],command['text'],path.stat().st_mtime)
            except (ValueError,KeyError,TypeError):pass
            path.unlink(missing_ok=True)
        signal=self.root/'clear-memory.signal'
        if not signal.exists():return
        with self.lock,self._database() as db:
            db.execute('BEGIN IMMEDIATE');db.execute('DELETE FROM preferences');db.execute('DELETE FROM pins')
            db.execute('DELETE FROM learning_state');db.execute('DELETE FROM learning_history');self._publish(db)
            # Retain event deduplication so queued/replayed old events cannot restore cleared choices.
            for path in (self.root/'ipc').glob('*.event'):
                if len(path.stem)==32 and all(c in '0123456789abcdef' for c in path.stem.lower()):path.unlink(missing_ok=True)
        signal.unlink(missing_ok=True)

def read_memories(root):
    """Settings reads a snapshot without becoming a second database writer."""
    path=Path(root)/'preferences.sqlite3'
    if not path.exists():return []
    db=sqlite3.connect(path.as_uri()+'?mode=ro',uri=True,timeout=2)
    try:return list(Preferences._rows(db))
    finally:db.close()

def request_memory_action(root,action,raw,text):
    commands=Path(root)/'memory-actions';commands.mkdir(parents=True,exist_ok=True)
    path=commands/(uuid.uuid4().hex+'.json');tmp=path.with_suffix('.tmp')
    tmp.write_text(json.dumps({'action':action,'input':raw,'text':text},ensure_ascii=False),encoding='utf-8')
    os.replace(tmp,path)

def export_logs(root,destination):
    """Export a bounded snapshot of existing logs; never contacts a provider."""
    root=Path(root);destination=Path(destination)
    if destination.suffix.lower() not in ('.csv','.jsonl'):raise ValueError('CSV or JSONL required')
    records=[];seen=set();logs=root/'logs'
    paths=sorted(path for path in logs.glob('imported-*/activity.jsonl*') if path.is_file() and not path.is_symlink())
    paths.extend(logs/name for name in ('activity.jsonl.3','activity.jsonl.2','activity.jsonl.1','activity.jsonl'))
    for path in paths:
        try:
            with path.open(encoding='utf-8') as handle:
                for line in handle:
                    try:
                        record=json.loads(line)
                        if isinstance(record,dict):
                            identity=record.get('event_id')
                            if identity and identity in seen:continue
                            if identity:seen.add(identity)
                            records.append(record)
                    except ValueError:continue
        except OSError:continue
    if destination.suffix.lower()=='.jsonl':
        destination.write_text(''.join(json.dumps(r,ensure_ascii=False)+'\n' for r in records),encoding='utf-8',newline='\n')
    else:
        fields=['timestamp','session','event_id','sequence','elapsed_ms','action','input','selected','source','position','candidates']
        with destination.open('w',encoding='utf-8-sig',newline='') as handle:
            writer=csv.DictWriter(handle,fieldnames=fields,extrasaction='ignore');writer.writeheader()
            for record in records:
                row={**record,'candidates':json.dumps(record.get('candidates',[]),ensure_ascii=False)}
                # Spreadsheet readers must treat user-generated text as data.
                for key in ('input','selected','source'):
                    if str(row.get(key,'')).startswith(('=','+','-','@')):row[key]="'"+row[key]
                writer.writerow(row)
    return len(records)
