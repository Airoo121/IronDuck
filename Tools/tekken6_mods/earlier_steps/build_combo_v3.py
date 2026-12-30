import importlib.util,struct,json,hashlib,pathlib
spec=importlib.util.spec_from_file_location('stages','work/build_stages_without_cemetery.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
b=bytearray(m.b);D=m.D;BASE=0x08c65000;A=m.Asm
m.rooms.R.update({'s2':18,'s3':19})
a=A(BASE)
a.li('v0',0x08bfDAf0);a.i(35,'v0','v0',0);a.branch(4,'v0','z','original')
a.i(35,'v0','v0',724);a.branch(4,'v0','z','original');a.i(35,'v0','v0',300);a.branch(4,'v0','z','original');a.i(35,'v0','v0',92)
a.add('v1','z',8);a.branch(4,'v0','v1','ghost');a.add('v1','z',16);a.branch(5,'v0','v1','original')
# Same network-side mapping used by the existing character selector: 1 -> slot0, 2 -> slot1.
a.li('v0',0x08c1b8f4);a.i(35,'v0','v0',0);a.branch(4,'v0','z','original');a.i(35,'v0','v0',100);a.add('v0','v0',-1);a.i(11,'v1','v0',2);a.branch(4,'v1','z','original')
a.i(35,'v1','s2',76);a.branch(5,'v0','v1','hide');a.jump(BASE+0x200)
a.label('ghost');a.i(35,'v0','s2',628);a.branch(5,'v0','z','hide');a.i(35,'v0','s3',628);a.branch(4,'v0','z','hide');a.jump(BASE+0x200)
# Reproduce displaced display flag check and its original delay-slot ra load.
a.label('original');a.i(35,'v0','s1',4);a.i(35,'ra','sp',52);a.branch(4,'v0','z','hidden_return');a.jump(0x08913964)
a.label('hide');a.i(35,'ra','sp',52);a.label('hidden_return');a.jump(0x08913974)
gate=a.done();assert len(gate)<=0x200
code=bytearray(0x600);code[:len(gate)]=gate
DRAW=0x088968dc
FMT=BASE+0x500
formats=[b'%A%F\0',b'%h%v\0',b'%S%C%d HIT COMBO\0',b'%S%C%d DAMAGE\0']
ptrs=[];cursor=0x500
for f in formats:ptrs.append(BASE+cursor);code[cursor:cursor+len(f)]=f;cursor+=len(f)
r=A(BASE+0x200)
# Native combo validity/countdown checks; never show idle zero values.
r.i(35,'v0','s1',36);r.branch(4,'v0','z','exit');r.i(35,'v0','s1',32);r.i(11,'v1','v0',2);r.branch(5,'v1','z','exit');r.i(35,'v0','s1',40);r.branch(4,'v0','z','exit')
# Resolve the same font slot (764) and font ID (+102) as the native renderer.
r.add('a2','z',0);r.li('v0',0x08bfdaf0);r.i(35,'v0','v0',0);r.branch(4,'v0','z','fontready');r.i(35,'v0','v0',712);r.branch(4,'v0','z','fontready');r.i(35,'v1','v0',764);r.i(11,'t0','v1',21);r.branch(4,'t0','z','fontready')
r.emit((3<<16)|(8<<11)|(5<<6));r.emit((3<<16)|(3<<11)|(3<<6));r.emit((8<<21)|(3<<16)|(3<<11)|35);r.emit((2<<21)|(3<<16)|(2<<11)|33);r.i(35,'v0','v0',204);r.branch(4,'v0','z','fontready');r.i(36,'a2','v0',102)
r.label('fontready');r.li('a0',ptrs[0]);r.add('a1','z',0);r.jump(DRAW,True)
r.li('a0',ptrs[1]);r.add('a1','z',5);r.add('a2','z',128);r.jump(DRAW,True)
r.li('a0',ptrs[2]);r.add('a1','z',150);r.li('a2',0xffffff00);r.i(35,'a3','s1',32);r.jump(DRAW,True)
r.li('a0',ptrs[1]);r.add('a1','z',5);r.add('a2','z',138);r.jump(DRAW,True)
r.li('a0',ptrs[3]);r.add('a1','z',100);r.li('a2',0xffff8000);r.i(35,'a3','s1',40);r.jump(DRAW,True)
r.label('exit');r.i(35,'ra','sp',52);r.jump(0x08913974)
render=r.done();assert len(render)<=0x300;code[0x200:0x200+len(render)]=render
off=0x0891395c-D
expected=bytes.fromhex('050040103400bf8f');assert b[off:off+8]==expected,b[off:off+8].hex()
b[off:off+8]=struct.pack('<II',0x08000000|((BASE>>2)&0x3ffffff),0)
assert len(b)<BASE-D;b.extend(bytes(BASE-D-len(b)));b.extend(code);struct.pack_into('<II',b,68,len(b)-4120,len(b)-4120)
report={'status':'EXPERIMENTAL - display rendering and multiplayer side mapping require live verification','sha256':hashlib.sha256(b).hexdigest(),'size':len(b),'combo_hook':'0x0891395c','payload':hex(BASE),'modes':{'8':'Ghost Battle observed','16':'Multiplayer observed'},'display':'two-line combo HUD, explicit two-line positions matched to supplied Practice screenshot; visual verification pending','removed_stage_ids':[3,4,8,9,10,11,16,17],'removed_stage_names':['Cemetery','City After Dark','Noh Theater','Fallen Colony','Urban War Zone',"Gargoyle's Perch",'Lightning Storm','Tunnel Disaster'],'stage_ids':m.stages,'base_stage_changes':m.patches}
if __name__=='__main__':
 pathlib.Path('work/combo-v3-eboot.bin').write_bytes(b);pathlib.Path('work/combo-v3-manifest.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
