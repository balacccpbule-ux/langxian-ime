"""Local-only reading recovery from owned IME commits, including deletions."""
from functools import lru_cache
from .core import normalize

def recover(lexicon,fragments,selected):
    if not isinstance(fragments,list) or not 2<=len(fragments)<=9 or not 2<=len(selected)<=64:return None
    original='';syllables=[]
    for part in fragments:
        text=part['text'];raw=part['input']
        if not all('\u4e00'<=c<='\u9fff' for c in text):return None
        # Prefer the actual typed reading. Unknown/partial native preedit may
        # only fall back to a unique dictionary reading, never guess a sound.
        if normalize(raw):tokens=lexicon.pronunciation(raw,text)
        else:
            readings=lexicon.readings.get(text,set())
            tokens=next(iter(readings)) if len(readings)==1 else None
        if not tokens or len(tokens)!=len(text):return None
        original+=text;syllables.extend(tokens)
    if len(original)>64:return None
    @lru_cache(maxsize=4096)
    def align(i,j):
        if j==len(selected):return {()}
        if i==len(original) or len(original)-i<len(selected)-j:return set()
        results=set(align(i+1,j))
        if original[i]==selected[j]:
            results.update((syllables[i],)+tail for tail in align(i+1,j+1))
        # Multiple readings for the same deletion are ambiguous: fail closed.
        return set(sorted(results)[:2])
    readings=align(0,0)
    if len(readings)!=1:return None
    tokens=next(iter(readings));raw=''.join(tokens)
    return (raw,tokens) if lexicon.faithful(raw,selected) else None
