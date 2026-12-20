"""Pin librime 1.13.1 binaries and predeploy the project-only public schema."""
import hashlib
import json
import os
import shutil
import subprocess
import urllib.request
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
VERSION="1.13.1"
ARCHIVES={
    "x64":"05fcf8cc2d058a0186dd9f04d6e021ad41687db50dc81e85cf655dfabfdf0009",
    "x86":"22cb6288a5b30fd47e63ea56a5e0620c7198dbb178570da148cc33e4b589147f",
}
DLLS={"x64":"2d8f1bc3737635a11d9fb1bfca4dc9e70533633930a8a0142a81ca879c39c45b", "x86":"cd3ccdb56cb5dd1b8483f501130d17a1631936d29bb006426d579b383256489c"}
def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def prepare():
    cache=ROOT/"build"/"rime-download";cache.mkdir(parents=True,exist_ok=True)
    seven=shutil.which("7z") or next((str(p) for p in (
        Path(os.environ.get("ProgramFiles","C:/Program Files"))/"7-Zip/7z.exe",
        Path(os.environ.get("ProgramFiles","C:/Program Files"))/"Rime/weasel-0.17.4/7z.exe",
    ) if p.exists()),None)
    if not seven:raise RuntimeError("7-Zip is required to unpack the pinned librime release")
    manifest={"version":VERSION,"license":"licenses/Rime-BSD-3-Clause.txt","architectures":{}}
    for arch,target in (("x64","x64"),("x86","Win32")):
        url=f"https://github.com/rime/librime/releases/download/{VERSION}/rime-1c23358-Windows-msvc-{arch}.7z"
        archive=cache/(arch+".7z")
        if not archive.exists():urllib.request.urlretrieve(url,archive)
        if digest(archive)!=ARCHIVES[arch]:raise RuntimeError("Pinned librime archive hash mismatch: "+arch)
        unpacked=cache/arch
        dll=unpacked/"dist/lib/rime.dll"
        if not dll.exists():subprocess.run([seven,"x",str(archive),"-o"+str(unpacked),"-y"],check=True,stdout=subprocess.DEVNULL)
        if digest(dll)!=DLLS[arch]:raise RuntimeError("Pinned librime DLL hash mismatch: "+arch)
        destination=ROOT/"build"/target;destination.mkdir(exist_ok=True)
        shutil.copy2(dll,destination/"rime.dll")
        manifest["architectures"][target]={"url":url,"archive_sha256":ARCHIVES[arch],"dll_sha256":DLLS[arch]}
    probe=ROOT/"build/rime-probe";(probe/"include").mkdir(parents=True,exist_ok=True)
    shutil.copy2(ROOT/"src/engine/librime/rime_api.h",probe/"include/rime_api.h")
    deployment=ROOT/"build/rime-prepared"
    for folder in ("bin","shared","user"):(deployment/folder).mkdir(parents=True,exist_ok=True)
    shutil.copy2(ROOT/"build/x64/rime.dll",deployment/"bin/rime.dll")
    for source in (ROOT/"data/rime").glob("*.yaml"):shutil.copy2(source,deployment/"shared"/source.name)
    for name in ("8105.dict.yaml","base.dict.yaml"):shutil.copy2(ROOT/"data"/name,deployment/"shared"/name)
    subprocess.run(["cmd","/c",str(ROOT/"tools/test-rime-probe.cmd"),str(deployment),"langxian","--deploy-only"],cwd=ROOT,check=True)
    shared=ROOT/"build/rime";shared.mkdir(exist_ok=True)
    for source in (deployment/"shared").glob("*.yaml"):shutil.copy2(source,shared/source.name)
    shutil.copytree(deployment/"user/build",shared/"build",dirs_exist_ok=True)
    (shared/"dependency-lock.json").write_text(json.dumps(manifest,indent=2),encoding="utf-8")
    print("Pinned librime x64/x86 and predeployed project schema")
if __name__=="__main__":prepare()
