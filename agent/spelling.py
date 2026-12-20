"""Validate Rime full/initial/nasal spellings without decoding or ranking text."""
from functools import lru_cache
from pathlib import Path

# Inventory derived from the project's public Rime Ice 8105 character readings.
SYLLABLES=frozenset(Path(__file__).with_name("pinyin_syllables.txt").read_text("utf-8").split())

@lru_cache(maxsize=256)
def input_segments(key):
    """Two bounded phonetic segmentations, with no guessed Chinese words."""
    if not key or len(key)>240 or not key.isascii() or not key.isalpha():return ()
    valid=SYLLABLES|{'lue','nue','zh','ch','sh'}
    paths=[[] for _ in range(len(key)+1)];paths[-1]=[()]
    for offset in range(len(key)-1,-1,-1):
        choices=[]
        for length in range(1,min(6,len(key)-offset)+1):
            token=key[offset:offset+length]
            if length==1 or token in valid:choices.extend((token,)+tail for tail in paths[offset+length])
        paths[offset]=sorted(choices,key=lambda tokens:(len(tokens),sum(t not in valid for t in tokens)))[:2]
    return tuple(paths[0])

def decoding_segments(key):
    """Keep a trailing non-pinyin vowel run with its adjacent Latin consonant.

    This is a decoder hypothesis only; matching_ends and fidelity stay strict.
    Valid syllables (including shui/xuexi/lue) are never split or rewritten.
    """
    paths=input_segments(key)
    if not paths:return ()
    tokens=list(paths[0]);end=len(tokens);start=end
    while start and len(tokens[start-1])==1 and tokens[start-1] in 'aeiouv':start-=1
    if start<end and any(t in 'iuv' for t in tokens[start:]):
        if start and len(tokens[start-1])==1:start-=1
        tail=''.join(tokens[start:])
        if start>=2 and 2<=len(tail)<=8:tokens=tokens[:start]+[tail]
    return tuple(tokens)

@lru_cache(maxsize=8192)
def split_reading(reading,count):
    @lru_cache(maxsize=512)
    def visit(offset,left):
        if left==0:return () if offset==len(reading) else None
        if len(reading)-offset<left:return None
        for length in range(min(7,len(reading)-offset),0,-1):
            syllable=reading[offset:offset+length]
            if syllable in SYLLABLES:
                tail=visit(offset+length,left-1)
                if tail is not None:return (syllable,)+tail
        return None
    return visit(0,count)

def reading_tokens(reading,text,explicit=""):
    tokens=tuple(explicit.split())
    if tokens and "".join(tokens)==reading and all(t in SYLLABLES for t in tokens):return tokens
    return split_reading(reading,len(text))

@lru_cache(maxsize=512)
def spellings(syllable):
    values=[syllable]
    if syllable in ("lve","nve"):values.append(syllable[0]+"ue")
    if syllable.endswith("ing"):values.append(syllable[:-1])
    elif syllable.endswith("in"):values.append(syllable+"g")
    values.append(syllable[0])
    if syllable[:2] in ("zh","ch","sh"):values.append(syllable[:2])
    return tuple(dict.fromkeys(values))

def matching_ends(input,offset,tokens):
    positions={offset}
    for syllable in tokens:
        positions={p+len(spelling) for p in positions for spelling in spellings(syllable) if input.startswith(spelling,p)}
        if not positions:return ()
    return positions
