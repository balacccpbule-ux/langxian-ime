"""Build public data for the Weasel fork in an isolated build directory."""
from pathlib import Path
import shutil
import subprocess
ROOT=Path(__file__).resolve().parents[1]

def main():
    stage=ROOT/'build/weasel-rime-prepared'
    for name in ('bin','shared','user'):(stage/name).mkdir(parents=True,exist_ok=True)
    shutil.copy2(ROOT/'build/x64/rime.dll',stage/'bin/rime.dll')
    for name in ('langxian.dict.yaml',):shutil.copy2(ROOT/'data/rime'/name,stage/'shared'/name)
    for name in ('8105.dict.yaml','base.dict.yaml'):shutil.copy2(ROOT/'data'/name,stage/'shared'/name)
    shutil.copy2(ROOT/'data/weasel/langxian.schema.yaml',stage/'shared/langxian.schema.yaml')
    default=(ROOT/'vendor/weasel/librime/data/minimal/default.yaml').read_text(encoding='utf-8')
    default=default.replace('  - schema: luna_pinyin\n  - schema: cangjie5','  - schema: langxian').replace('page_size: 5','page_size: 6')
    # The schema declares its own shortcut bindings; Ctrl+C/V remain application shortcuts.
    (stage/'shared/default.yaml').write_text(default,encoding='utf-8')
    shutil.copy2(ROOT/'vendor/weasel/output/data/weasel.yaml',stage/'shared/weasel.yaml')
    shutil.copy2(ROOT/'data/weasel/weasel.custom.yaml',stage/'user/weasel.custom.yaml')
    subprocess.run(['cmd','/c',str(ROOT/'tools/test-rime-probe.cmd'),str(stage),'langxian','--deploy-only'],cwd=ROOT,check=True)
    destination=ROOT/'build/weasel-data';destination.mkdir(exist_ok=True)
    for path in (stage/'shared').glob('*.yaml'):shutil.copy2(path,destination/path.name)
    shutil.copytree(stage/'user/build',destination/'build',dirs_exist_ok=True)
    assets=ROOT/'vendor/weasel/output/langxian-assets'
    assets.mkdir(exist_ok=True)
    shutil.copy2(ROOT/'data/lexicon.tsv',assets/'lexicon.tsv')
    print('Prepared isolated Weasel schema:',destination)
if __name__=='__main__':main()
