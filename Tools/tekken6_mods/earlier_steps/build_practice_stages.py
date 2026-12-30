"""Extend Practice's native wall selector; preserve the TEST 02 executable."""
from pathlib import Path
import ast, struct, hashlib, shutil, json

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'outputs/Tekken 6 V5 - Restored Stages + Stage Pool TEST 02.iso'
DEST=ROOT/'outputs/Tekken 6 V5 - Multiplayer Stages + Practice Selection TEST 03.iso'
EXPECTED='703a1f386e28ccd4faa137483b3f397a0607a25576333b514764ae379675a00b'
D=0x08803000; START=417792*2048; OLD_SIZE=4597248
BASE=0x08C65800; DRAW=BASE+0x200; TABLE=BASE+0x400; PTRS=BASE+0x480
STAGES=[26,27,0,1,2,3,4,5,6,7,8,9,10,11,16,17,18,19,20]
# Import only the assembler definition; avoid rebuilding earlier payloads.
tree=ast.parse((ROOT/'work/build_selector_public.py').read_text())
nodes=[node for node in tree.body if isinstance(node,ast.ClassDef) and node.name=='Asm']
R={'z':0,'v0':2,'v1':3,'a0':4,'a1':5,'a2':6,'a3':7,'t0':8,'t1':9,'t2':10,'t3':11,
   's0':16,'s1':17,'s6':22,'sp':29,'ra':31}
env={'struct':struct,'R':R}
exec(compile(ast.Module(body=nodes,type_ignores=[]),'assembler','exec'),env)
Asm=env['Asm']
def digest(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert digest(SOURCE)==EXPECTED
assert not DEST.exists()
with SOURCE.open('rb') as f:f.seek(START);old=f.read(OLD_SIZE)
b=bytearray(old)
def w(va):return struct.unpack_from('<I',b,va-D)[0]
assert w(0x08933C80)==0x0c000000|((0x08998FE0>>2)&0x3ffffff)
assert w(0x08933C84)==0x2410001a
assert b[0x08933024-D:0x0893302C-D]==struct.pack('<II',0x27bdfff0,0xafb00000)

# The native branch has already filtered L/R. Scan the stage IDs, wrap, write
# the selected ID to the existing Practice game state, then reuse native UI flow.
a=Asm(BASE)
a.jump(0x08998FE0,True)
a.i(35,'t0','v0',356);a.li('t1',TABLE);a.add('t2','z',0)
a.label('scan');a.i(35,'t3','t1',0);a.branch(4,'t0','t3','found')
a.add('t1','t1',4);a.add('t2','t2',1);a.i(11,'t3','t2',len(STAGES))
a.branch(5,'t3','z','scan');a.add('t2','z',0)
a.label('found');a.li('t0',0x00400000);a.emit((17<<21)|(8<<16)|(8<<11)|36)
a.branch(5,'t0','z','left')
a.add('t2','t2',1);a.i(11,'t3','t2',len(STAGES));a.branch(5,'t3','z','store')
a.add('t2','z',0);a.branch(4,'z','z','store')
a.label('left');a.add('t2','t2',-1);a.add('t3','z',-1);a.branch(5,'t2','t3','store')
a.add('t2','z',len(STAGES)-1)
a.label('store');a.li('t1',TABLE);a.emit((10<<16)|(10<<11)|(2<<6))
a.emit((9<<21)|(10<<16)|(9<<11)|33);a.i(35,'t0','t1',0);a.i(43,'t0','v0',356)
a.add('a0','z',2278);a.move('a1','z');a.move('a2','z');a.jump(0x089673D0,True)
a.add('s0','s6',160);a.jump(0x089335A0)
cycle=a.done();assert len(cycle)<=0x200

# Keep native localized Wall On/Off labels. Other IDs reuse TEST 02's stage
# strings in the native text widget rather than drawing an emulator overlay.
a=Asm(DRAW);a.add('sp','sp',-16);a.i(43,'s0','sp',0);a.i(43,'s1','sp',4)
a.i(43,'ra','sp',8);a.move('s0','a0');a.jump(0x08998FE0,True)
a.i(35,'t0','v0',356);a.add('t1','z',26);a.branch(4,'t0','t1','native')
a.add('t1','z',27);a.branch(4,'t0','t1','native');a.i(11,'t1','t0',32)
a.branch(4,'t1','z','native');a.li('t1',0x08C64900)
a.emit((8<<16)|(8<<11)|(2<<6));a.emit((8<<21)|(9<<16)|(9<<11)|33)
a.i(35,'a1','t1',0);a.branch(4,'a1','z','native');a.add('a0','s0',2352)
a.i(35,'s0','sp',0);a.i(35,'s1','sp',4);a.i(35,'ra','sp',8);a.add('sp','sp',16)
a.jump(0x0897AC9C)
a.label('native');a.move('a0','s0');a.i(35,'s0','sp',0);a.i(35,'s1','sp',4)
a.i(35,'ra','sp',8);a.add('sp','sp',16)
a.add('sp','sp',-16);a.i(43,'s0','sp',0);a.jump(0x0893302C)
draw=a.done();assert len(draw)<=0x200
payload=bytearray(0x480);payload[:len(cycle)]=cycle
payload[0x200:0x200+len(draw)]=draw
struct.pack_into('<%dI'%len(STAGES),payload,0x400,*STAGES)
assert len(b)<=BASE-D;b.extend(bytes(BASE-D-len(b)));b.extend(payload)
for va,target in [(0x08933C80,BASE),(0x08933024,DRAW)]:
    struct.pack_into('<II',b,va-D,0x08000000|((target>>2)&0x3ffffff),0)
struct.pack_into('<II',b,68,len(b)-4120,len(b)-4120)

def build_iso():
    size=len(b);end=START+((size+2047)//2048)*2048
    patches=[(49314,struct.pack('<I',size)+struct.pack('>I',size)),
             (32848,struct.pack('<I',end//2048)+struct.pack('>I',end//2048))]
    with SOURCE.open('rb') as f:
        f.seek(49306);assert f.read(8)==struct.pack('<I',417792)+struct.pack('>I',417792)
        assert f.read(8)==struct.pack('<I',OLD_SIZE)+struct.pack('>I',OLD_SIZE)
    shutil.copyfile(SOURCE,DEST)
    with DEST.open('r+b') as f:
        for pos,data in patches:f.seek(pos);f.write(data)
        f.seek(START);f.write(b);f.write(bytes(end-START-size))
    with SOURCE.open('rb') as f,DEST.open('rb') as g:
        pos=0
        while pos<START:
            chunk=bytearray(f.read(min(4*1024*1024,START-pos)))
            for offset,data in patches:
                lo=max(pos,offset);hi=min(pos+len(chunk),offset+len(data))
                if lo<hi:chunk[lo-pos:hi-pos]=data[lo-offset:hi-offset]
            assert g.read(len(chunk))==chunk;pos+=len(chunk)
        assert g.read(len(b))==b
    assert digest(SOURCE)==EXPECTED and DEST.stat().st_size==end
    report={'output':str(DEST),'sha256':digest(DEST),'base_sha256':EXPECTED,
            'practice_stage_ids':STAGES,'practice_selector':'Left/right on native Wall On/Off option',
            'multiplayer':'TEST 02 menu and pool retained','runtime_verified':False,
            'rank_meter_added':False,'punish_added':False,'counter_hit_added':False}
    (ROOT/'work/practice-test-03-eboot.bin').write_bytes(b)
    (ROOT/'outputs/practice-test-03.json').write_text(json.dumps(report,indent=2))
    print(json.dumps(report,indent=2))

if __name__=='__main__':build_iso()
