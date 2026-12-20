"""Shared Windows user storage, outside virtualized AppData."""
import os
from pathlib import Path

def default_root():
    override=os.environ.get('LANGXIAN_DATA_DIR')
    return Path(override) if override else Path(os.environ['USERPROFILE'])/'.langxian-ime'

def legacy_roots():
    local=Path(os.environ['LOCALAPPDATA'])
    yield local/'LangXianIME'
