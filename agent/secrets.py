"""Windows CurrentUser DPAPI; compatible with ConvertFrom-SecureString hex."""
import ctypes
import csv
import os
import subprocess
import tempfile
from pathlib import Path
from ctypes import wintypes
from .data_paths import default_root,legacy_roots

class Blob(ctypes.Structure):
    _fields_=[("size",wintypes.DWORD),("data",ctypes.POINTER(ctypes.c_ubyte))]

def default_key_root():
    # AppData is virtualized when launched by a packaged desktop application.
    # Login-started Weasel and the settings UI must share one protected key.
    return Path(os.environ["USERPROFILE"])/".langxian-ime"

def key_path(root=None):
    return Path(root if root is not None else default_key_root())/"secrets"/"deepseek-key.dpapi"

def _legacy_key_roots():
    yield from legacy_roots()

def physical_path(path):
    """Report the actual storage view, without exposing any file contents."""
    path=Path(path).resolve()
    kernel=ctypes.WinDLL("kernel32",use_last_error=True)
    kernel.CreateFileW.argtypes=[wintypes.LPCWSTR,wintypes.DWORD,wintypes.DWORD,ctypes.c_void_p,wintypes.DWORD,wintypes.DWORD,wintypes.HANDLE]
    kernel.CreateFileW.restype=wintypes.HANDLE
    kernel.GetFinalPathNameByHandleW.argtypes=[wintypes.HANDLE,wintypes.LPWSTR,wintypes.DWORD,wintypes.DWORD]
    kernel.GetFinalPathNameByHandleW.restype=wintypes.DWORD
    kernel.CloseHandle.argtypes=[wintypes.HANDLE]
    handle=kernel.CreateFileW(str(path),0,7,None,3,0x02000000,None)
    if handle==ctypes.c_void_p(-1).value:return str(path)
    try:
        buf=ctypes.create_unicode_buffer(32768)
        size=kernel.GetFinalPathNameByHandleW(handle,buf,len(buf),0)
        return buf.value if 0<size<len(buf) else str(path)
    finally:kernel.CloseHandle(handle)

def secure_directory(path, *, low_integrity=False):
    path=Path(path);path.mkdir(parents=True,exist_ok=True)
    result=subprocess.run(["whoami","/user","/fo","csv","/nh"],capture_output=True,text=True,creationflags=0x08000000,check=True)
    sid=next(csv.reader([result.stdout.strip()]))[1]
    subprocess.run(["icacls",str(path),"/inheritance:r","/grant:r",f"*{sid}:(OI)(CI)F","*S-1-5-18:(OI)(CI)F"],capture_output=True,creationflags=0x08000000,check=True)
    if low_integrity:
        # Only transient IPC is writable by low-integrity host applications.
        # The current-user DACL still excludes other users; settings and keys
        # remain outside this directory at their original integrity level.
        subprocess.run(["icacls",str(path),"/setintegritylevel","(OI)(CI)L"],capture_output=True,creationflags=0x08000000,check=True)

def _crypt(data,protect):
    raw=(ctypes.c_ubyte*len(data)).from_buffer_copy(data)
    source=Blob(len(data),raw);target=Blob()
    api=ctypes.WinDLL("crypt32",use_last_error=True)
    function=api.CryptProtectData if protect else api.CryptUnprotectData
    function.argtypes=[ctypes.POINTER(Blob),ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,wintypes.DWORD,ctypes.POINTER(Blob)]
    function.restype=wintypes.BOOL
    if not function(ctypes.byref(source),None,None,None,None,1,ctypes.byref(target)):
        raise RuntimeError("DPAPI operation failed")
    try: return ctypes.string_at(target.data,target.size)
    finally:
        kernel=ctypes.WinDLL("kernel32");kernel.LocalFree.argtypes=[ctypes.c_void_p];kernel.LocalFree(target.data)

def _read_protected(path):
    with path.open('rb') as source: blob=source.read(32769)
    if len(blob)>32768:raise RuntimeError("Invalid protected key")
    raw=blob.decode('utf-8-sig').strip()
    key=_crypt(bytes.fromhex(raw),False).decode("utf-16le")
    if not 8<=len(key.strip())<=512:raise RuntimeError("Invalid protected key")
    return key,blob

def _write_protected(target,blob,*,replace):
    secure_directory(target.parent)
    fd,name=tempfile.mkstemp(prefix='deepseek-key-',suffix='.tmp',dir=target.parent)
    tmp=Path(name)
    try:
        with os.fdopen(fd,'wb') as output:output.write(blob)
        if replace:os.replace(tmp,target)
        else:
            # Publish complete ciphertext atomically without overwriting a key
            # saved concurrently by the settings UI (Windows rename semantics).
            try:os.rename(tmp,target)
            except FileExistsError:pass
    finally:tmp.unlink(missing_ok=True)

def read_key(root=None):
    target=key_path(root)
    if target.exists():return _read_protected(target)[0]
    if root is not None:return None  # explicit roots are isolated test/import data
    unreadable=False
    for legacy in _legacy_key_roots():
        source=key_path(legacy)
        if not source.exists():continue
        try:_,blob=_read_protected(source)
        except (OSError,ValueError,UnicodeError,RuntimeError):
            unreadable=True;continue
        _write_protected(target,blob,replace=False)
        return _read_protected(target)[0]
    if unreadable:raise RuntimeError("Existing protected key is unreadable")
    return None

def save_key(key,root=None):
    if not isinstance(key,str) or not 8<=len(key.strip())<=512: raise ValueError("密钥格式无效")
    _write_protected(key_path(root),_crypt(key.strip().encode("utf-16le"),True).hex().encode('ascii'),replace=True)
