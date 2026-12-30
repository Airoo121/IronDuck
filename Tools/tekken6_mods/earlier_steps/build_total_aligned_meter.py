"""Add a read-only native rank-points HUD to verified stage TEST10."""
from pathlib import Path
import struct,hashlib,ast,json,shutil
ROOT=Path(__file__).resolve().parents[1];D=0x08803000;START=417792*2048;BASE=0x08C66000;HOOK=0x08C65000;DRAW=0x088968DC;TABLE=0x08B8D7A4
SRC=ROOT/'outputs/Tekken 6 V5 - Unified Stage Pool TEST 10.iso';DEST=ROOT/'outputs/Tekken 6 V5 - Solid Animated Rank Meter TEST 19.iso'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(SRC)=='4655fda2b2a7122cc2fdd569edda6f595b6408b59a5779865d5a4fa7ac5a4579'
with SRC.open('rb') as f:
 f.seek(49314);size=struct.unpack('<I',f.read(4))[0];f.seek(START);old=f.read(size)
b=bytearray(old);original=bytes(b[HOOK-D:HOOK-D+8]);assert original==struct.pack('<II',0x3C0208BF,0x3442DAF0)
R={'z':0,'v0':2,'v1':3,'a0':4,'a1':5,'a2':6,'a3':7,'t0':8,'t1':9,'t2':10,'t3':11,'t4':12,'t5':13,'t6':14,'t7':15,'s0':16,'s1':17,'s2':18,'s3':19,'s4':20,'s5':21,'s6':22,'s7':23,'t8':24,'t9':25,'sp':29,'ra':31}
tree=ast.parse((ROOT/'work/build_selector_public.py').read_text());env={'struct':struct,'R':R};exec(compile(ast.Module(body=[n for n in tree.body if isinstance(n,ast.ClassDef) and n.name=='Asm'],type_ignores=[]),'asm','exec'),env);A=env['Asm'];a=A(BASE)
STATE=BASE+0x2000;TEXT=BASE+0x1800;strings={};data=bytearray()
for key,s in [('font','%A%F'),('pos','%h%v'),('title','%S%CRANK PROGRESS'),('track','%S%C[----------------------------------------]'),('fill','%S%CI'),('points','%S%C%d / %d'),('left','%S%CDEMOTION'),('safe','%S%CRANK FLOOR'),('right','%S%CPROMOTION'),('max','%S%CMAX RANK'),('gain','%S%C+%d'),('loss','%S%C%d'),('promoted','%S%CPROMOTION!'),('demoted','%S%CDEMOTION!'),('rank','%S%CRANK %d')]:
 strings[key]=TEXT+len(data);data.extend(s.encode()+b'\0')
rank_names=['BEGINNER', '9TH KYU', '8TH KYU', '7TH KYU', '6TH KYU', '5TH KYU', '4TH KYU', '3RD KYU', '2ND KYU', '1ST KYU', '1ST DAN', '2ND DAN', '3RD DAN', '4TH DAN', 'MENTOR', 'MASTER', 'ROGUE', 'BRAWLER', 'MARAUDER', 'BERSERKER', 'WARRIOR', 'AVENGER', 'VINDICATOR', 'JUGGERNAUT', 'VANQUISHER', 'DESTROYER', 'CONQUEROR', 'SAVIOR', 'CHAMPION', 'OVERLORD', 'SAGE', 'LEGEND', 'FUJIN', 'RAIJIN', 'YAKSA', 'RAKSASA', 'ASURA', 'DRAGON LORD', 'TEKKEN LORD', 'TEKKEN EMPEROR', 'TEKKEN GOD']
rank_text=[]
for name in rank_names:
 rank_text.append(TEXT+len(data));data.extend(('%S%C'+name).encode()+b'\0')
assert len(data)<0x700
saved=['t4','t5','t6','t7','v0','v1','a0','a1','a2','a3','t0','t1','t2','t3','s0','s1','s2','s3','s4','s5','s6','s7','ra']
a.add('sp','sp',-112)
for i,r in enumerate(saved):a.i(43,r,'sp',i*4)
# The two fighter HUD callbacks run each frame. Render the local meter once.
a.i(35,'v0','s2',76);a.branch(5,'v0','z','exit')
a.li('s6',0x08BFDAF0);a.i(35,'s6','s6',0);a.branch(4,'s6','z','exit')
a.i(35,'v0','s6',724);a.branch(4,'v0','z','exit');a.i(35,'v0','v0',300);a.branch(4,'v0','z','exit');a.i(35,'t1','v0',92)
a.add('t2','z',8);a.branch(4,'t1','t2','modeok');a.add('t2','z',16);a.branch(5,'t1','t2','exit');a.label('modeok');a.i(43,'t1','sp',92)
# Phase 7 was observed at the paused YOU WIN result. Other phases stay hidden.
a.li('v0',0x08C140B4);a.i(35,'v0','v0',0);a.add('t2','z',7);a.branch(5,'v0','t2','exit')
a.i(35,'t3','s6',744);a.branch(4,'t3','z','exit');a.add('t2','z',16);a.branch(4,'t1','t2','online')
a.i(35,'s0','t3',152);a.branch(4,'s0','z','exit');a.i(36,'v0','s0',96);a.branch(4,'v0','z','playerok');a.i(35,'s0','t3',176);a.branch(4,'s0','z','exit');a.i(36,'v0','s0',96);a.branch(5,'v0','z','exit');a.jump(BASE) if False else None
a.branch(4,'z','z','playerok');a.label('online')
a.li('v0',0x08C1B8F4);a.i(35,'v0','v0',0);a.branch(4,'v0','z','exit');a.i(35,'v0','v0',100);a.add('v0','v0',-1);a.i(11,'v1','v0',2);a.branch(4,'v1','z','exit')
a.emit((2<<16)|(3<<11)|(4<<6));a.emit((2<<16)|(2<<11)|(3<<6));a.emit((3<<21)|(2<<16)|(3<<11)|33);a.emit((11<<21)|(3<<16)|(3<<11)|33);a.i(35,'s0','v1',152)
a.label('playerok');a.branch(4,'s0','z','exit');a.i(36,'s4','s0',325);a.i(11,'v0','s4',41);a.branch(4,'v0','z','exit');a.i(33,'s1','s0',326)

# Find the score event recorded by the native score routine wrapper.
a.li('t4',STATE);a.i(35,'v0','t4',0);a.branch(4,'v0','s0','eventfound');a.add('t4','t4',64);a.i(35,'v0','t4',0);a.branch(5,'v0','s0','noevent');a.label('eventfound')
a.i(36,'v0','s0',324);a.i(35,'v1','t4',32);a.branch(5,'v0','v1','noevent')
a.i(35,'v0','t4',16);a.branch(4,'v0','z','noevent');a.add('v1','z',1);a.branch(5,'v0','v1','eventready')
a.i(43,'s4','t4',24);a.i(43,'s1','t4',28);a.add('v0','z',2);a.i(43,'v0','t4',16)
a.label('eventready');a.i(35,'v0','t4',24);a.branch(5,'v0','s4','refreshfinal');a.i(35,'v0','t4',28);a.branch(4,'v0','s1','finalready');a.label('refreshfinal');a.i(43,'s4','t4',24);a.i(43,'s1','t4',28);a.i(43,'z','t4',20);a.label('finalready');a.i(35,'t5','t4',20);a.i(11,'v0','t5',100);a.branch(4,'v0','z','noanimation');a.add('t5','t5',1);a.i(43,'t5','t4',20)
# Interpolate for 100 simulation frames (about 1.67 s at 60 fps).
a.i(35,'t6','t4',8);a.i(35,'t7','t4',28);a.i(35,'v0','t4',4);a.i(35,'v1','t4',24);a.branch(4,'v0','v1','normalanim')
a.i(11,'t0','t5',51);a.branch(4,'t0','z','secondhalf')
a.move('s4','v0');a.emit((16<<0)) if False else None
# Old-rank half: fill to promotion threshold or drain to zero.
a.emit((4<<0)) if False else None
a.emit((2<<16)|(8<<11)|(2<<6));a.li('t1',TABLE);a.emit((8<<21)|(9<<16)|(8<<11)|33);a.i(33,'t7','t0',2)
a.emit((2<<21)|(3<<16)|(8<<11)|42);a.branch(5,'t0','z','firsttarget');a.add('t7','z',0);a.label('firsttarget');a.emit((13<<16)|(13<<11)|(1<<6));a.branch(4,'z','z','ease')
a.label('secondhalf');a.move('s4','v1');a.emit((3<<16)|(8<<11)|(2<<6));a.li('t1',TABLE);a.emit((8<<21)|(9<<16)|(8<<11)|33);a.i(33,'t6','t0',0);a.add('t5','t5',-50);a.emit((13<<16)|(13<<11)|(1<<6));a.branch(4,'z','z','ease')
a.label('normalanim');a.move('s4','v1')
a.label('ease')
# smoothstep(t): (300*t*t - 2*t*t*t)/1000, fixed point 0..1000.
a.emit((13<<21)|(13<<16)|25);a.emit((8<<11)|18);a.add('t1','z',300);a.emit((8<<21)|(9<<16)|25);a.emit((10<<11)|18);a.emit((8<<21)|(13<<16)|25);a.emit((9<<11)|18);a.emit((9<<16)|(9<<11)|(1<<6));a.emit((10<<21)|(9<<16)|(10<<11)|35);a.add('t1','z',1000);a.emit((10<<21)|(9<<16)|26);a.emit((10<<11)|18)
a.emit((15<<21)|(14<<16)|(8<<11)|35);a.emit((8<<21)|(10<<16)|24);a.emit((8<<11)|18);a.emit((8<<21)|(9<<16)|26);a.emit((8<<11)|18);a.emit((14<<21)|(8<<16)|(17<<11)|33);a.branch(4,'z','z','noanimation')
a.label('noevent');a.add('t4','z',0);a.label('noanimation')

a.emit((20<<16)|(2<<11)|(2<<6));a.li('v1',TABLE);a.emit((2<<21)|(3<<16)|(2<<11)|33);a.i(33,'s3','v0',2);a.add('s5','z',0)
# Kyu points accumulate across ranks; Dan ranks demote at zero, not at the
# table's rank-reset starting score. 1st Dan has a zero floor and cannot demote.
a.i(11,'v1','s4',10);a.branch(4,'v1','z','floorready');a.branch(4,'s4','z','floorready');a.i(33,'s5','v0',-2);a.label('floorready')
a.emit((19<<21)|(21<<16)|(2<<11)|35);a.i(10,'v1','v0',1);a.branch(5,'v1','z','exit')
# Compute 40 filled segments, clamp negative/overflow values.
a.emit((17<<21)|(21<<16)|(3<<11)|35);a.emit((3<<21)|(0<<16)|(8<<11)|42);a.branch(5,'t0','z','zero');a.emit((2<<21)|(3<<16)|(8<<11)|42);a.branch(5,'t0','z','full')
a.add('t0','z',144);a.emit((3<<21)|(8<<16)|25);a.emit((3<<11)|18);a.emit((3<<21)|(2<<16)|27);a.emit((21<<11)|18);a.branch(4,'z','z','fractionready');a.label('zero');a.add('s5','z',0);a.branch(4,'z','z','fractionready');a.label('full');a.add('s5','z',144);a.label('fractionready')
a.i(43,'t4','sp',96)
# Resolve the same font slot as the existing V5 HUD.
a.add('a2','z',0);a.i(35,'v0','s6',712);a.branch(4,'v0','z','fontready');a.i(35,'v1','v0',764);a.i(11,'t0','v1',21);a.branch(4,'t0','z','fontready')
a.emit((3<<16)|(8<<11)|(5<<6));a.emit((3<<16)|(3<<11)|(3<<6));a.emit((8<<21)|(3<<16)|(3<<11)|35);a.emit((2<<21)|(3<<16)|(2<<11)|33);a.i(35,'v0','v0',204);a.branch(4,'v0','z','fontready');a.i(36,'a2','v0',102);a.label('fontready');a.li('a0',strings['font']);a.add('a1','z',0);a.jump(DRAW,True)
def pos(x,y):
 a.li('a0',strings['pos']);a.add('a1','z',x);a.add('a2','z',y);a.i(35,'v0','sp',92);a.add('v1','z',16);label='position_'+str(len(a.words)) if hasattr(a,'words') else 'position_'+str(x)+'_'+str(y);a.branch(5,'v0','v1',label);a.add('a1','a1',312);a.add('a2','a2',0);a.label(label);a.jump(DRAW,True)
def text(key,color=0xffffffff):
 a.li('a0',strings[key]);a.add('a1','z',70 if key in ('safe','left','right','max') else 100);a.li('a2',color);a.jump(DRAW,True)

# Rank names, headings and promotion/demotion labels are hidden.
# Graphic fill width is clamped to [0,144], then used identically for fill and highlight.
a.i(11,'v0','s5',145);a.branch(5,'v0','z','widthsafe');a.add('s5','z',144);a.label('widthsafe')
a.emit((21<<16)|(2<<11)|(2<<6));a.li('v1',BASE+0x1200);a.emit((2<<21)|(3<<16)|(2<<11)|33);a.i(35,'v0','v0',0);a.li('v1',STATE+128+2*80);a.i(43,'v0','v1',24);a.i(43,'v0','v1',104)
# Reset absolute geometry each result frame, independently of the prior mode.
a.i(35,'t0','sp',92);a.add('t1','z',16);a.branch(4,'t0','t1','rightgeometry')
for i,(x,y) in enumerate(((10.,195.),(12.,197.),(12.,197.),(12.,197.))):
 a.li('t0',STATE+128+i*80);a.li('t1',struct.unpack('<I',struct.pack('<f',x))[0]);a.i(43,'t1','t0',0);a.li('t1',struct.unpack('<I',struct.pack('<f',y))[0]);a.i(43,'t1','t0',4)
a.branch(4,'z','z','geometryready');a.label('rightgeometry')
for i,(x,y) in enumerate(((322.,195.),(324.,197.),(324.,197.),(324.,197.))):
 a.li('t0',STATE+128+i*80);a.li('t1',struct.unpack('<I',struct.pack('<f',x))[0]);a.i(43,'t1','t0',0);a.li('t1',struct.unpack('<I',struct.pack('<f',y))[0]);a.i(43,'t1','t0',4)
a.label('geometryready')
a.li('v0',STATE+448);a.add('v1','z',1);a.i(43,'v1','v0',0)
pos(10,213);a.li('a0',strings['points']);a.add('a1','z',80);a.li('a2',0xffffffff);a.move('a3','s1');a.move('t0','s3');a.jump(DRAW,True)
a.i(35,'t4','sp',96);a.branch(4,'t4','z','exit');a.i(35,'v0','t4',12);a.branch(4,'v0','z','exit');a.i(10,'v1','v0',0);a.branch(5,'v1','z','lossdelta')
pos(120,213);a.li('a0',strings['gain']);a.li('a2',0xff00bfff);a.branch(4,'z','z','deltadraw');a.label('lossdelta');pos(120,213);a.li('a0',strings['loss']);a.li('a2',0xffff8000);a.label('deltadraw');a.add('a1','z',80);a.i(35,'t4','sp',96);a.i(35,'a3','t4',12);a.jump(DRAW,True)
a.label('exit')
for i,r in enumerate(saved):a.i(35,r,'sp',i*4)
a.add('sp','sp',112);a.emit(struct.unpack_from('<I',original,0)[0]);a.emit(struct.unpack_from('<I',original,4)[0]);a.jump(HOOK+8)
code=a.done();assert len(code)<0x800
payload=bytearray(0x2200);payload[:len(code)]=code;payload[0x1800:0x1800+len(data)]=data;struct.pack_into('<41I',payload,0x1f00,*rank_text)


# Native untextured quad path: same descriptor ABI used by the fade sprite.
helper=A(BASE+0xe00);helper.add('sp','sp',-96);helper.i(43,'ra','sp',92);helper.i(43,'a0','sp',88)
helper.i(35,'t1','a0',76);helper.i(35,'t0','a0',72)
helper.i(43,'t0','t1',0);helper.i(43,'t0','t1',16)
for off in (0,4):
 helper.i(35,'t0','a0',off);helper.i(43,'t0','t1',4+off)
helper.i(43,'z','t1',12);helper.i(43,'z','t1',28)
# Two screen-space vertices: packed ABGR, float x/y/z.
helper.i(49,'z','a0',0);helper.i(49,'v0','a0',24);helper.emit(0x46020000);helper.i(57,'z','t1',20)
helper.i(49,'z','a0',4);helper.i(49,'v0','a0',28);helper.emit(0x46020000);helper.i(57,'z','t1',24)
for off,value in ((0,6),(4,12),(8,0x420),(12,0x80000001)):
 helper.li('t0',value);helper.i(43,'t0','sp',off)
helper.li('t0',STATE+452);helper.i(35,'v0','t0',0);helper.i(43,'v0','sp',16)
helper.i(35,'t0','sp',88);helper.i(43,'v0','t0',68);helper.i(35,'a1','t0',76);helper.move('a0','sp');helper.add('a2','z',2);helper.jump(0x08AC8BCC,True)
helper.i(35,'ra','sp',92);helper.add('sp','sp',96);helper.ret();hc=helper.done();assert len(hc)<0x400
payload[0xe00:0xe00+len(hc)]=hc
for width in range(145):struct.pack_into('<f',payload,0x1200+width*4,float(width))
rectangles=[(10.,195.,148.,10.,(.32,.38,.48,1.)),(12.,197.,144.,6.,(.035,.045,.075,1.)),(12.,197.,0.,6.,(.03,.62,.95,1.)),(12.,197.,0.,2.,(.45,.86,1.,1.))]
for i,(x,y,width,height,color) in enumerate(rectangles):
 off=0x2080+i*80
 struct.pack_into('<12f4fII',payload,off,x,y,110.,0.,0.,0.,width,height,1.,1.,0.,0.,*color,0x420,0)
 struct.pack_into('<II',payload,off+72,int.from_bytes(bytes(round(c*255) for c in color),'little'),BASE+0x1480+i*32)


# Consume the graphic request during actual native glyph rendering, after the
# UI projection/queue has been established, instead of the earlier HUD update.
GLYPH=0x08970590;GLYPH_WRAP=BASE+0x800;GLYPH_TRAMP=BASE+0xc00
prologue=bytes(old[GLYPH-D:GLYPH-D+8]);assert prologue==struct.pack('<II',0x27BDFFF0,0x3C060001)
g=A(GLYPH_WRAP);g.add('sp','sp',-208);g.i(43,'ra','sp',200);g.i(43,'a1','sp',192);g.jump(GLYPH_TRAMP,True)
volatile=['v0','v1','a0','a1','a2','a3','t0','t1','t2','t3','t4','t5','t6','t7','t8','t9']
for i,r in enumerate(volatile):g.i(43,r,'sp',i*4)
for f in range(20):g.emit((57<<26)|(29<<21)|(f<<16)|(64+f*4))
g.li('t0',STATE+452);g.i(35,'t1','sp',192);g.i(43,'t1','t0',4);g.i(35,'t1','t1',68);g.i(43,'t1','t0',0)
g.li('t0',STATE+448);g.i(35,'t1','t0',0);g.branch(4,'t1','z','glyphreturn');g.i(43,'z','t0',0)
g.li('t0',0x08C140B4);g.i(35,'t0','t0',0);g.add('t1','z',7);g.branch(5,'t0','t1','glyphreturn')
g.li('a0',STATE+128);g.jump(BASE+0xe00,True);g.li('a0',STATE+208);g.jump(BASE+0xe00,True)
g.li('t0',STATE+288);g.i(35,'t1','t0',24);g.branch(4,'t1','z','glyphreturn');g.move('a0','t0');g.jump(BASE+0xe00,True);g.li('a0',STATE+368);g.jump(BASE+0xe00,True)
g.label('glyphreturn')
for i,r in enumerate(volatile):g.i(35,r,'sp',i*4)

for f in range(20):g.emit((49<<26)|(29<<21)|(f<<16)|(64+f*4))
g.i(35,'ra','sp',200);g.add('sp','sp',208);g.ret();gc=g.done();assert len(gc)<0x400
payload[0x800:0x800+len(gc)]=gc
t=A(GLYPH_TRAMP)
for word in struct.unpack('<II',prologue):t.emit(word)
t.jump(GLYPH+8);tc=t.done();payload[0xc00:0xc00+len(tc)]=tc
struct.pack_into('<II',b,GLYPH-D,0x08000000|((GLYPH_WRAP>>2)&0x3ffffff),0)

wrappers=[]
for n,(target,playerreg) in enumerate([(0x0883AEDC,'a1'),(0x0883ADAC,'a2')]):
 addr=BASE+0x2200+n*0x400;w=A(addr);tramp=addr+0x380;prologue=bytes(old[target-D:target-D+8])
 w.add('sp','sp',-64);w.i(43,'ra','sp',60)
 for i,r in enumerate(['t0','t1','t2','t3']):w.i(43,r,'sp',i*4)
 w.i(43,playerreg,'sp',40);w.add('t3','z',0);w.li('t0',0x08BFDAF0);w.i(35,'t0','t0',0);w.branch(4,'t0','z','captureend');w.i(35,'t0','t0',744);w.branch(4,'t0','z','captureend');w.i(35,'t1','t0',152);w.li('t3',STATE);w.branch(4,'t1',playerreg,'capturescore');w.i(35,'t1','t0',176);w.add('t3','t3',64);w.branch(4,'t1',playerreg,'capturescore');w.add('t3','z',0);w.branch(4,'z','z','captureend')
 w.label('capturescore');w.i(43,playerreg,'t3',0);w.i(36,'t0',playerreg,325);w.i(43,'t0','t3',4);w.i(33,'t0',playerreg,326);w.i(43,'t0','t3',8);w.i(36,'t0',playerreg,324);w.i(43,'t0','t3',32);w.i(43,'z','t3',16)
 w.label('captureend');w.i(43,'t3','sp',36)
 for i,r in enumerate(['t0','t1','t2','t3']):w.i(35,r,'sp',i*4)
 w.jump(tramp,True)
 for i,r in enumerate(['t0','t1','t2','t3']):w.i(43,r,'sp',i*4)
 w.i(35,'t3','sp',36);w.branch(4,'t3','z','return');w.i(35,'t0','sp',40);w.i(33,'t1','t0',326);w.i(35,'t2','t3',8);w.emit((9<<21)|(10<<16)|(9<<11)|35);w.i(43,'t1','t3',12);w.branch(4,'t1','z','return');w.add('t0','z',1);w.i(43,'t0','t3',16);w.i(43,'z','t3',20)
 w.label('return')
 for i,r in enumerate(['t0','t1','t2','t3']):w.i(35,r,'sp',i*4)
 w.i(35,'ra','sp',60);w.add('sp','sp',64);w.ret();wc=w.done();assert len(wc)<0x380
 while len(payload)<addr-BASE+0x400:payload.extend(b'\0')
 payload[addr-BASE:addr-BASE+len(wc)]=wc
 t=A(tramp)
 for word in struct.unpack('<II',prologue):t.emit(word)
 t.jump(target+8);tc=t.done();payload[tramp-BASE:tramp-BASE+len(tc)]=tc
 struct.pack_into('<II',b,target-D,0x08000000|((addr>>2)&0x3ffffff),0)
 wrappers.append({'native_function':hex(target),'wrapper':hex(addr),'player_argument':playerreg,'original':prologue.hex()})
# Replace only the drawing portion of the native reward summary in Ghost result phase.
BONUS=0x0892B16C;BW=BASE+0x2a00
bonus_original=bytes(old[BONUS-D:BONUS-D+8]);assert bonus_original==struct.pack('<II',0x3C01C190,0x44810000)
w=A(BW);w.add('sp','sp',-112)
bsaved=['v0','v1','a0','a1','a2','a3','t0','t1','t2','t3','t4','t5','t6','t7','t8','t9','ra']
for i,r in enumerate(bsaved):w.i(43,r,'sp',i*4)
w.li('t0',0x08BFDAF0);w.i(35,'t0','t0',0);w.branch(4,'t0','z','bonusoriginal');w.i(35,'t0','t0',724);w.branch(4,'t0','z','bonusoriginal');w.i(35,'t0','t0',300);w.branch(4,'t0','z','bonusoriginal');w.i(35,'t0','t0',92);w.add('t1','z',8);w.branch(5,'t0','t1','bonusoriginal')
w.li('t0',0x08C140B4);w.i(35,'t0','t0',0);w.add('t1','z',7);w.branch(5,'t0','t1','bonusoriginal')
# Native result stores each fighter's six reward fields at s4+C4, stride 24.
w.emit((21<<16)|(8<<11)|(5<<6));w.emit((21<<16)|(9<<11)|(3<<6));w.emit((8<<21)|(9<<16)|(8<<11)|35);w.emit((8<<21)|(20<<16)|(8<<11)|33);w.i(35,'t0','t0',0xd8);w.i(43,'t0','sp',72)
# Select the same font as the rank numbers, rather than inheriting native bonus font state.
w.li('t2',0x08BFDAF0);w.i(35,'t2','t2',0);w.add('a2','z',0);w.i(35,'t0','t2',712);w.branch(4,'t0','z','rewardfont');w.i(35,'t1','t0',764);w.i(11,'v0','t1',21);w.branch(4,'v0','z','rewardfont')
w.emit((9<<16)|(2<<11)|(5<<6));w.emit((9<<16)|(9<<11)|(3<<6));w.emit((2<<21)|(9<<16)|(9<<11)|35);w.emit((8<<21)|(9<<16)|(8<<11)|33);w.i(35,'t0','t0',204);w.branch(4,'t0','z','rewardfont');w.i(36,'a2','t0',102)
w.label('rewardfont');w.li('a0',strings['font']);w.add('a1','z',0);w.jump(DRAW,True)
reward_text=BASE+0x17a0;reward_pos=BASE+0x17e0
w.li('a0',reward_pos);w.add('a1','z',10);w.add('a2','z',236);w.jump(DRAW,True)
w.li('a0',reward_text);w.add('a1','z',70);w.li('a2',0xffffffff);w.i(35,'a3','sp',72);w.jump(DRAW,True)
for i,r in enumerate(bsaved):w.i(35,r,'sp',i*4)
w.add('sp','sp',112);w.jump(0x0892B0B0)
w.label('bonusoriginal')
for i,r in enumerate(bsaved):w.i(35,r,'sp',i*4)
w.add('sp','sp',112)
for word in struct.unpack('<II',bonus_original):w.emit(word)
w.jump(BONUS+8);bc=w.done();assert len(bc)<0x600
payload.extend(bytes(0x600));payload[0x2a00:0x2a00+len(bc)]=bc
for offset,string in ((0x17a0,'%S%CReward Earned: %dG'),(0x17e0,'%h%v')):payload[offset:offset+len(string)+1]=string.encode()+b'\0'
struct.pack_into('<II',b,BONUS-D,0x08000000|((BW>>2)&0x3ffffff),0)
assert len(b)<=BASE-D;b.extend(bytes(BASE-D-len(b)));b.extend(payload);struct.pack_into('<II',b,68,len(b)-4120,len(b)-4120);struct.pack_into('<II',b,HOOK-D,0x08000000|((BASE>>2)&0x3ffffff),0)
def build_iso():
 assert not DEST.exists();size=len(b);end=START+((size+2047)//2048)*2048;patches=[(49314,struct.pack('<I',size)+struct.pack('>I',size)),(32848,struct.pack('<I',end//2048)+struct.pack('>I',end//2048))]
 shutil.copyfile(SRC,DEST)
 with DEST.open('r+b') as f:
  for o,data in patches:f.seek(o);f.write(data)
  f.seek(START);f.write(b);f.write(bytes(end-START-size));f.truncate(end)
 with SRC.open('rb') as f,DEST.open('rb') as g:
  pos=0
  while pos<START:
   chunk=bytearray(f.read(min(4*1024*1024,START-pos)))
   for o,data in patches:
    lo=max(pos,o);hi=min(pos+len(chunk),o+len(data))
    if lo<hi:chunk[lo-pos:hi-pos]=data[lo-o:hi-o]
   assert g.read(len(chunk))==chunk;pos+=len(chunk)
  assert g.read(len(b))==b
 (ROOT/'work/rank-meter-test19-eboot.bin').write_bytes(b)
 report={'output':str(DEST),'sha256':sha(DEST),'base':'TEST10','rank_table':hex(TABLE),'rank_byte':'player+325','signed_points':'player+326','hook':hex(HOOK),'payload':hex(BASE),'code_bytes':len(code),'modes':[8,16],'result_phase':7,'display':'solid screen-space sprite bar using the native font draw order, 144-pixel clamped animated fill, points/threshold and signed delta; custom rank headings and promotion/demotion labels hidden','position':'Ghost bottom left; multiplayer right side aligned with TOTAL (322,195), numbers below at (322,213); Ghost single-line Reward Earned below rank numbers at (10,236)', 'native_score_hooks':wrappers,'animation_frames':100,'glyph_render_hook':hex(GLYPH),'render_pass':'native font batch hook; format 12 untextured screen-space sprites; font ordering handle copied each call','runtime_verified':False, 'changes':'Hide custom rank labels and promotion/demotion text; move multiplayer only to lower right; replace Ghost result bonus drawing with Rewards Earned and native total','remaining':'Experimental: verify score capture, result timing, transitions, spacing and both multiplayer sides in game. Top-rank win requirements are not a points-only promotion target.'}
 (ROOT/'outputs/visual-rank-meter-test19.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':build_iso()
