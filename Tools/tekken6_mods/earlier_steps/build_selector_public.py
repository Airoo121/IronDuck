import struct, pathlib, hashlib, json
ROOT=pathlib.Path(__file__).resolve().parent.parent
SRC=__import__('pathlib').Path(__import__('os').environ['T6_EBOOT'])
DELTA=0x08803000; BASE=0x08c64000; DATA=BASE+0x300; GROUP=DATA+8; TEXT=DATA+24
UPDATE=0x08a086ec; DRAW=0x088968dc; INPUT=0x088aa658; VTABLE=0x08bc0280
R={'z':0,'v0':2,'v1':3,'a0':4,'a1':5,'a2':6,'a3':7,'t0':8,'t1':9,'t2':10,'t3':11,'s0':16,'s1':17,'sp':29,'ra':31}
class Asm:
 def __init__(self,base):self.base=base;self.words=[];self.labels={};self.fix=[]
 @property
 def pc(self):return self.base+4*len(self.words)
 def emit(self,w):self.words.append(w)
 def label(self,n):self.labels[n]=self.pc
 def i(self,op,rt,rs,imm):self.emit((op<<26)|(R[rs]<<21)|(R[rt]<<16)|(imm&65535))
 def add(self,rt,rs,n):self.i(9,rt,rs,n)
 def move(self,rd,rs):self.emit((R[rs]<<21)|(R[rd]<<11)|33)
 def li(self,r,v):self.i(15,r,'z',(v>>16)&65535);self.i(13,r,r,v&65535)
 def branch(self,op,rs,rt,label):self.fix.append((len(self.words),label));self.i(op,rt,rs,0);self.emit(0)
 def jump(self,addr,link=False):self.emit(((3 if link else 2)<<26)|((addr>>2)&0x3ffffff));self.emit(0)
 def ret(self):self.emit(0x03e00008);self.emit(0)
 def done(self):
  for i,l in self.fix:self.words[i]|=((self.labels[l]-(self.base+i*4+4))//4)&65535
  return struct.pack('<%dI'%len(self.words),*self.words)
a=Asm(BASE)
a.add('sp','sp',-32);a.i(43,'ra','sp',24);a.i(43,'s0','sp',16);a.i(43,'s1','sp',20);a.move('s0','a0');a.li('s1',DATA)
a.i(35,'t0','s0',104);a.branch(4,'t0','z','exit')
a.i(35,'t0','s1',4);a.branch(4,'t0','z','input');a.add('t0','t0',-1);a.i(43,'t0','s1',4);a.branch(4,'z','z','exit')
a.label('input');a.add('a0','z',1);a.jump(INPUT,True);a.i(12,'t0','v0',0x300);a.add('t1','z',0x100);a.branch(4,'t0','t1','left');a.add('t1','z',0x200);a.branch(5,'t0','t1','exit')
a.i(35,'t0','s1',0);a.add('t0','t0',1);a.i(11,'t1','t0',21);a.branch(5,'t1','z','store');a.add('t0','z',0);a.branch(4,'z','z','store')
a.label('left');a.i(35,'t0','s1',0);a.add('t0','t0',-1);a.add('t1','z',-1);a.branch(5,'t0','t1','store');a.add('t0','z',20)
a.label('store');a.i(43,'t0','s1',0);a.add('t1','z',8);a.i(43,'t1','s1',4)
a.branch(4,'t0','z','public')
a.li('t1',int.from_bytes(b'T6RO','little'));a.i(43,'t1','s1',8)
a.li('t1',int.from_bytes(b'OM01','little'));a.i(43,'t1','s1',12)
a.add('t1','z',48)
a.label('digits');a.i(11,'t2','t0',10);a.branch(5,'t2','z','digitsdone');a.add('t0','t0',-10);a.add('t1','t1',1);a.branch(4,'z','z','digits')
a.label('digitsdone');a.add('t0','t0',48)
fmt=b'%h%v%F%CL/R: Room 01 / 20\0';digit=fmt.index(b'01')
a.i(40,'t1','s1',14);a.i(40,'t0','s1',15);a.i(40,'t1','s1',24+digit);a.i(40,'t0','s1',25+digit)
a.branch(4,'z','z','exit')
a.label('public');a.li('t1',int.from_bytes(b'BTLL','little'));a.i(43,'t1','s1',8);a.li('t1',int.from_bytes(b'OBBY','little'));a.i(43,'t1','s1',12)
a.label('exit');a.move('a0','s0');a.i(35,'s0','sp',16);a.i(35,'s1','sp',20);a.i(35,'ra','sp',24);a.add('sp','sp',32);a.jump(UPDATE)
update=a.done();renderaddr=(BASE+len(update)+15)&~15
r=Asm(renderaddr);r.add('sp','sp',-32);r.i(43,'ra','sp',24);r.li('t0',DATA);r.i(35,'t0','t0',0);r.li('a0',TEXT);r.branch(5,'t0','z','draw');r.li('a0',DATA+64);r.label('draw');r.add('a1','z',14);r.add('a2','z',220);r.add('a3','z',255);r.li('t0',0xffffffff);r.jump(DRAW,True);r.i(35,'ra','sp',24);r.add('sp','sp',32);r.ret();render=r.done()
publicfmt=b'%h%v%F%CL/R: Public BTLLOBBY\0'
assert renderaddr+len(render)<=DATA
payload=bytearray(0x300+64+len(publicfmt));payload[:len(update)]=update;payload[renderaddr-BASE:renderaddr-BASE+len(render)]=render
struct.pack_into('<II',payload,0x300,0,0);payload[0x308:0x311]=b'BTLLOBBY\0';payload[0x318:0x318+len(fmt)]=fmt;payload[0x340:]=publicfmt
b=bytearray(SRC.read_bytes());assert hashlib.sha256(b).hexdigest()=='e0ed418952c51032796ebc54584592a9f6075495229f6d12d5065f3186bcb55f'
ph=struct.unpack_from('<8I',b,52);assert ph==(1,4120,142622744,3696448,4154024,4583468,7,4096)
# Discard unmapped trailer, and explicitly preserve original zero-initialized BSS.
b=b[:ph[1]+ph[4]];b.extend(bytes(BASE-DELTA-len(b)));b.extend(payload)
newsize=len(b)-ph[1];struct.pack_into('<II',b,52+16,newsize,newsize)
patches=[]
def patch(va,expected,data):
 o=va-DELTA;assert b[o:o+len(expected)]==expected,(hex(va),b[o:o+len(expected)].hex());b[o:o+len(data)]=data;patches.append({'address':hex(va),'before':expected.hex(),'after':data.hex()})
patch(VTABLE+14*4,struct.pack('<II',UPDATE,0x08a086e4),struct.pack('<II',BASE,renderaddr))
g=Asm(0x08a00774);g.i(15,'v0','z',GROUP>>16);g.emit(0x03e00008);g.i(13,'v0','v0',GROUP&65535)
patch(0x08a00774,bytes.fromhex('bc08023c0800e00354f34224'),g.done())
manifest={'status':'experimental, not gameplay verified','payload':hex(BASE),'data':hex(DATA),'group':hex(GROUP),'text':hex(TEXT),'update':hex(BASE),'render':hex(renderaddr),'update_bytes':len(update),'render_bytes':len(render),'patches':patches,'elf_sha256':hashlib.sha256(b).hexdigest(),'elf_size':len(b),'original_mem_end':hex(ph[2]+ph[5])}
if __name__=='__main__':
 (ROOT/'work/selector-public-eboot.bin').write_bytes(b);(ROOT/'work/selector-public-manifest.json').write_text(json.dumps(manifest,indent=2));print(json.dumps(manifest,indent=2))
