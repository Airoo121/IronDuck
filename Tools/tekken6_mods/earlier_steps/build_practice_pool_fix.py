"""Extend the remaining small stage-pool configuration in TEST 03."""
from pathlib import Path
import hashlib,struct,shutil,json
root=Path(__file__).resolve().parents[1]
source=root/'outputs/Tekken 6 V5 - Multiplayer Stages + Practice Selection TEST 03.iso'
dest=root/'outputs/Tekken 6 V5 - Practice Pool Fix TEST 04.iso'
expected='71bb0026be52235aeaf95736e0966779d7b2ec3ba3f64097504e55e267c8b3e0'
va=0x08B92660;offset=417792*2048+va-0x08803000
def digest(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert digest(source)==expected
with source.open('rb') as f:
    f.seek(offset-8)
    assert struct.unpack('<3I',f.read(12))==(0x120000,0x120000,0xB0000)
assert not dest.exists()
shutil.copyfile(source,dest)
with dest.open('r+b') as f:f.seek(offset);f.write(struct.pack('<I',0x120000))
actual=[]
with source.open('rb') as a,dest.open('rb') as b:
    pos=0
    while True:
        x,y=a.read(4*1024*1024),b.read(4*1024*1024)
        assert len(x)==len(y)
        if not x:break
        if x!=y:actual.extend(pos+i for i,(v,w) in enumerate(zip(x,y)) if v!=w)
        pos+=len(x)
assert actual==[offset+2] and digest(source)==expected
report={'output':str(dest),'sha256':digest(dest),'base_sha256':expected,
        'patch_address':hex(va),'old_pool_bytes':0xB0000,'new_pool_bytes':0x120000,
        'changed_byte_offsets':actual,'all_three_stage_pool_sizes':[0x120000]*3,
        'retained':'TEST 03 Practice selector, multiplayer stages, rooms, icon and combo HUD',
        'runtime_verified':False,
        'limitation':'Candidate for Practice loading stalls; failing Practice capture and per-stage loading tests still required.'}
(root/'outputs/practice-pool-test-04.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
