"""Prepare pinned Weasel dependencies without starting/stopping any IME."""
from pathlib import Path
import hashlib
import os
import shutil
import subprocess
import urllib.request
from prepare_rime import prepare

ROOT=Path(__file__).resolve().parents[1]
WEASEL=ROOT/'vendor/weasel'
BOOST_HASH='81a4d10075731966477276c47324ecd9cac02da49899d36c48eba66e40014f25'

def main():
    prepare()
    for arch,target in (('x64','lib64'),('x86','lib')):
        source=ROOT/'build/rime-download'/arch/'dist'
        (WEASEL/target).mkdir(exist_ok=True)
        shutil.copy2(source/'lib/rime.lib',WEASEL/target/'rime.lib')
        shutil.copytree(source/'include',WEASEL/'librime/include',dirs_exist_ok=True)
    shutil.copy2(ROOT/'build/x64/rime.dll',WEASEL/'output/rime.dll')
    boost=WEASEL/'deps/boost_1_84_0'
    if not boost.exists():
        archive=ROOT/'build/boost_1_84_0.7z'
        if not archive.exists():urllib.request.urlretrieve('https://archives.boost.io/release/1.84.0/source/boost_1_84_0.7z',archive)
        if hashlib.sha256(archive.read_bytes()).hexdigest()!=BOOST_HASH:raise RuntimeError('Boost archive hash mismatch')
        seven=shutil.which('7z') or str(WEASEL/'output/7z.exe')
        subprocess.run([seven,'x',str(archive),'-o'+str(WEASEL/'deps'),'-y'],check=True,stdout=subprocess.DEVNULL)
    vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=Path(os.environ['LX_VS']) if os.environ.get('LX_VS') else Path(subprocess.check_output([str(vswhere),'-latest','-products','*','-property','installationPath'],text=True).strip())
    if not (boost/'b2.exe').exists():
        bootstrap=boost/'bootstrap-local.cmd'
        bootstrap.write_text('@echo off\ncall "'+str(vs/'VC/Auxiliary/Build/vcvarsall.bat')+'" x64 >nul\nif errorlevel 1 exit /b 1\ncall "%~dp0bootstrap.bat" vc143\n',encoding='utf-8')
        subprocess.run(['cmd','/c',str(bootstrap)],cwd=boost,check=True)
    version=(vs/'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt').read_text().strip()
    compiler=(vs/'VC/Tools/MSVC'/version/'bin/Hostx64/x86/cl.exe').as_posix()
    setup=(vs/'VC/Auxiliary/Build/vcvarsall.bat').as_posix()
    (boost/'project-config.jam').write_text(f'import option ;\nusing msvc : 14.3 : "{compiler}" : <setup>"{setup}" ;\noption.set keep-going : false ;\n',encoding='utf-8')
    print('Prepared pinned Rime imports, headers, Boost source and local compiler configuration.')
if __name__=='__main__':main()
