"""Restore the ordinary stage menu in verified-hash V5 and retain pool experiment 01."""
from pathlib import Path
import struct, hashlib, json, shutil

root = Path(__file__).resolve().parents[1]
source = root / 'outputs/Tekken 6 V5 - Stage Pool EXPERIMENT 01.iso'
dest = root / 'outputs/Tekken 6 V5 - Restored Stages + Stage Pool TEST 02.iso'
expected = '1c01c6cc24d6433c6b71a2c03f46f234bf169bf5da04db2210f55b3f5c6eb27a'
delta, start, size = 0x08803000, 417792 * 2048, 4597248
names = {0:'Mystical Forest',1:"High Roller's Club",2:'Temple Grounds',3:'Cemetery',
         4:'City After Dark',5:'Fiesta del Tomate',6:'Rustic Asia',7:'Manji Valley',
         8:'Noh Theater',9:'Fallen Colony',10:'Urban War Zone',11:"Gargoyle's Perch",
         16:'Lightning Storm',17:'Tunnel Disaster',18:'Electric Fountain',
         19:'Anger of the Earth',20:'Hidden Retreat (Sheep)'}
stages = [28,29,30,31] + list(names) + [40]
old_stages = [28,29,30,31] + [s for s in names if s not in (3,4,8,9,10,11,16,17)] + [40]
def sha(path):
    with path.open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(source) == expected
assert not dest.exists()
with source.open('rb') as f:
    f.seek(start); before = f.read(size)
b = bytearray(before)
def word(va): return struct.unpack_from('<I',b,va-delta)[0]
def setword(va,value): struct.pack_into('<I',b,va-delta,value)
def put(va,data): b[va-delta:va-delta+len(data)] = data
assert word(0x08B9265C) == 0x120000
assert word(0x08B9C7D8) == 0x08C64800
assert word(0x08B9C7DC) == len(old_stages)
for i,s in enumerate(old_stages): assert word(0x08C64800+i*8) == s
for i,s in enumerate(stages):
    put(0x08C64800+i*8,struct.pack('<I4B',s,i,i,(i-1)%len(stages),(i+1)%len(stages)))
put(0x08C64900,bytes(32*4))
cursor=0x08C64A00
for s,name in names.items():
    text=name.encode('ascii')+b'\0'
    assert cursor+len(text) <= 0x08C65000
    setword(0x08C64900+s*4,cursor);put(cursor,text);cursor+=len(text)
mask=sum(1<<s for s in stages if s!=40)
assert word(0x08C6440C)>>26 == 15 and word(0x08C64410)>>26 == 13
setword(0x08C6440C,(word(0x08C6440C)&0xffff0000)|(mask>>16))
setword(0x08C64410,(word(0x08C64410)&0xffff0000)|(mask&65535))
setword(0x08B9C7DC,len(stages))
for va in (0x08930610,0x08932498,0x089324B8,0x08932594,0x089334E0):
    old=word(va);assert old>>26==9 and old&65535==len(old_stages)-1
    setword(va,(old&0xffff0000)|(len(stages)-1))
for va in range(0x08933F30,0x08933F60,4):
    old=word(va)
    if old>>26==9 and old&65535==len(old_stages)-1:
        setword(va,(old&0xffff0000)|(len(stages)-1))
# Validate stage eligibility, menu navigation, labels and random sentinel.
for i,s in enumerate(stages):
    rec=struct.unpack_from('<I4B',b,0x08C64800-delta+i*8)
    assert rec==(s,i,i,(i-1)%len(stages),(i+1)%len(stages))
    if s!=40: assert mask&(1<<s)
assert stages[-1]==40 and len(stages)*8<=0x100
assert b[0x08C65000-delta:] == before[0x08C65000-delta:], 'Combo payload changed'
shutil.copyfile(source,dest)
with dest.open('r+b') as f: f.seek(start);f.write(b)
changes=[start+i for i,(a,c) in enumerate(zip(before,b)) if a!=c]
with source.open('rb') as a,dest.open('rb') as c:
    pos=0;actual=[]
    while True:
        x,y=a.read(4*1024*1024),c.read(4*1024*1024)
        assert len(x)==len(y)
        if not x:break
        if x!=y:actual.extend(pos+i for i,(v,w) in enumerate(zip(x,y)) if v!=w)
        pos+=len(x)
assert actual==changes and sha(source)==expected
report={'output':str(dest),'sha256':sha(dest),'base_sha256':expected,
        'stage_ids':stages,'stage_names':names,'restored_ids':[3,4,8,9,10,11,16,17],
        'random_includes_restored':True,'pool_bytes':0x120000,
        'maximum_named_stage_primary_bytes':1142912,'changed_bytes':len(changes),
        'runtime_status':'Pending loading and rematch tests on the restored stages',
        'practice_selection_added':False,'rank_meter_added':False,
        'punish_added':False,'counter_hit_added':False}
(root/'outputs/restored-stage-pool-test-02.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
