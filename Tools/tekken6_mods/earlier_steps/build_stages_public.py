import importlib.util,struct,hashlib,json,pathlib
spec=importlib.util.spec_from_file_location('rooms','work/build_selector_public.py');rooms=importlib.util.module_from_spec(spec);spec.loader.exec_module(rooms)
b=bytearray(rooms.b);original=bytes(b);D=rooms.DELTA;Asm=rooms.Asm
BASE=0x08c64400;TABLE=0x08c64800;PTRS=0x08c64900;STRINGS=0x08c64a00
names={0:'Mystical Forest',1:"High Roller's Club",2:'Temple Grounds',3:'Cemetery',4:'City After Dark',5:'Fiesta del Tomate',6:'Rustic Asia',7:'Manji Valley',8:'Noh Theater',9:'Fallen Colony',10:'Urban War Zone',11:"Gargoyle's Perch",16:'Lightning Storm',17:'Tunnel Disaster',18:'Electric Fountain',19:'Anger of the Earth',20:'Hidden Retreat (Sheep)'}
# Keep the original four concrete slots and the original Random sentinel.
stages=[28,29,30,31]+list(names)+[40];last=len(stages)-1
payload=bytearray(STRINGS-BASE);patches=[]
def put(va,data):
 off=va-BASE
 if off+len(data)>len(payload):payload.extend(bytes(off+len(data)-len(payload)))
 payload[off:off+len(data)]=data
def patch(va,expected,data):
 off=va-D;assert b[off:off+len(expected)]==expected,hex(va)
 assert len(expected)==len(data);b[off:off+len(data)]=data
 patches.append(dict(address=hex(va),before=expected.hex(),after=data.hex()))
def wordpatch(va,old,new):patch(va,struct.pack('<I',old),struct.pack('<I',new))
def hook(va,target):patch(va,original[va-D:va-D+8],struct.pack('<II',0x08000000|((target>>2)&0x3ffffff),0))
for i,s in enumerate(stages):put(TABLE+i*8,struct.pack('<I4B',s,i,i,(i-1)%len(stages),(i+1)%len(stages)))
cur=STRINGS
for s,name in names.items():
 text=name.encode('ascii')+b'\0';put(cur,text);put(PTRS+s*4,struct.pack('<I',cur));cur+=len(text)
# Eligibility: explicit bitmask; no invalid/boss/practice IDs newly enabled.
mask=sum(1<<s for s in stages if s!=40)
a=Asm(BASE);a.i(11,'v0','a0',32);a.branch(4,'v0','z','return');a.li('v0',mask)
a.emit((4<<21)|(2<<16)|(2<<11)|6) # srlv v0,v0,a0
a.i(12,'v0','v0',1);a.label('return');a.ret();put(BASE,a.done())
MAIN=BASE+0x80
rooms.R['s2']=18
a=Asm(MAIN);a.move('t0','s1');a.add('t1','z',40);a.branch(5,'t0','t1','resolved');a.i(35,'t0','s2',4288);a.emit((8<<16)|(8<<11)|(2<<6));a.emit((8<<21)|(18<<16)|(8<<11)|33);a.i(35,'t0','t0',4292);a.label('resolved');a.i(11,'v0','t0',32);a.branch(4,'v0','z','original');a.li('v1',PTRS)
a.emit((8<<16)|(2<<11)|(2<<6));a.emit((2<<21)|(3<<16)|(2<<11)|33);a.i(35,'v0','v0',0)
a.branch(4,'v0','z','original');a.move('a1','v0');a.label('original');a.jump(0x0897ac9c);put(MAIN,a.done())
SECOND=BASE+0x180
a=Asm(SECOND);a.i(11,'v0','a1',32);a.branch(4,'v0','z','original');a.li('v1',PTRS)
a.emit((5<<16)|(2<<11)|(2<<6));a.emit((2<<21)|(3<<16)|(2<<11)|33);a.i(35,'v0','v0',0)
a.branch(4,'v0','z','original');a.move('a1','v0');a.add('a0','a0',2352);a.jump(0x0897ac9c)
a.label('original');a.add('sp','sp',-16);a.add('v0','z',30);a.jump(0x08932f58);put(SECOND,a.done())
assert SECOND+len(a.done())<TABLE
# Relocate menu and count. Update original Random-index boundaries/defaults individually.
wordpatch(0x08b9c7d8,0x08b9c7e0,TABLE);wordpatch(0x08b9c7dc,5,len(stages))
for va in (0x08930610,0x08932498,0x089324b8,0x08932594,0x089334e0):
 old=struct.unpack_from('<I',b,va-D)[0];assert old>>26==9 and old&65535==4
 wordpatch(va,old,(old&0xffff0000)|last)
# Third rebuild's random default is checked below from its actual instruction.
for va in range(0x08933f30,0x08933f60,4):
 old=struct.unpack_from('<I',b,va-D)[0]
 if old>>26==9 and old&65535==4:wordpatch(va,old,(old&0xffff0000)|last)
hook(0x0899c710,BASE)
old=struct.unpack_from('<I',b,0x08932570-D)[0];assert old==0x0c000000|((0x0897ac9c>>2)&0x3ffffff)
wordpatch(0x08932570,old,0x0c000000|((MAIN>>2)&0x3ffffff))
hook(0x08932f50,SECOND)
assert len(b)<=BASE-D;b.extend(bytes(BASE-D-len(b)));b.extend(payload)
struct.pack_into('<II',b,68,len(b)-4120,len(b)-4120)
manifest={'status':'EXPERIMENTAL: not boot/menu/gameplay verified','stage_ids':stages,'added_names':names,'random_index':last,'patches':patches,'payload':hex(BASE),'table':hex(TABLE),'names':hex(PTRS),'sha256':hashlib.sha256(b).hexdigest(),'size':len(b),'room_elf_sha256':hashlib.sha256(original).hexdigest(),'limitations':['Additional labels are English','Both peers must use the identical experimental build','Stage geometry/loading and network synchronization untested']}
if __name__=='__main__':
 pathlib.Path('work/stages-public-eboot.bin').write_bytes(b)
 pathlib.Path('work/stages-public-manifest.json').write_text(json.dumps(manifest,indent=2));print(json.dumps(manifest,indent=2))
