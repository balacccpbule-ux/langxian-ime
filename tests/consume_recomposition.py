"""Consume real events from the isolated TSF fixture; never the live user root."""
import os,sys,json
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from agent.core import Lexicon
from agent.preferences import Preferences
from agent.activity_log import ActivityLog
root=Path(os.environ['LANGXIAN_DATA_DIR']).resolve()
assert 'weasel-tsf' in root.parts and root.parent.name.startswith('local-')
lex=Lexicon('data/lexicon.tsv');memory=Preferences(root,lex,lambda:True)
events=[json.loads(p.read_text('utf-8')) for p in (root/'ipc').glob('*.event')]
(root/'recomposition-fixture.json').write_text(json.dumps([e for e in events if e.get('action')=='recompose'],ensure_ascii=False,indent=2),encoding='utf-8')
log=ActivityLog(root,lambda:False,memory);log.tick()
assert 'yuyuda\t雨愈大' in memory.snapshot()
print('actual_TSF_recomposition_consumed_into_memory=1')
