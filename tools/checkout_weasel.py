"""Prepare a new, private build checkout. Refuse to overwrite a pre-existing tree."""
from pathlib import Path
import json, shutil, subprocess, sys
ROOT=Path(__file__).resolve().parents[1]
TREE=ROOT/'vendor/weasel'
PINS={'librime':'1c23358157934bd6e6d6981f0c0164f05393b497','plum':'cab9ed35289f2022b6888503750d2dfb1851dbe0'}
def git(*args):
    subprocess.run(['git',*map(str,args)],check=True)
def check(p,expected):
    actual=subprocess.check_output(['git','-C',str(p),'rev-parse','HEAD'],text=True).strip()
    if actual!=expected:raise RuntimeError('Unexpected source revision: '+p.name)
def main(local=None):
    if TREE.exists():raise FileExistsError('vendor/weasel already exists. Use a clean checkout to rebuild.')
    manifest=json.loads((ROOT/'docs/sources.json').read_text(encoding='utf8'))['weasel']
    overlay=ROOT/'weasel-overlay'
    paths=sorted(p.relative_to(overlay).as_posix() for p in overlay.rglob('*') if p.is_file())
    if paths!=sorted(manifest['modified']):raise ValueError('Source overlay does not match manifest')
    TREE.parent.mkdir(exist_ok=True)
    if local:
        git('clone','--no-hardlinks','--no-checkout',local,TREE)
    else:
        git('clone','--branch','0.17.4','--depth','1',manifest['upstream'],TREE)
    git('-C',TREE,'checkout','--detach',manifest['commit'])
    check(TREE,manifest['commit'])
    if local:
        for name,sha in PINS.items():
            git('clone','--no-hardlinks','--no-checkout',local/name,TREE/name)
            git('-C',TREE/name,'checkout','--detach',sha)
    else:
        git('-C',TREE,'submodule','update','--init','--depth','1','librime','plum')
    for name,sha in PINS.items():check(TREE/name,sha)
    for rel in paths:
        path=TREE/rel
        path.parent.mkdir(exist_ok=True,parents=True)
        shutil.copyfile(overlay/rel,path)
    print('Applied',len(paths),'files to Weasel',manifest['commit'])
if __name__=='__main__':
    main(Path(sys.argv[1]).resolve() if len(sys.argv)>1 else None)
