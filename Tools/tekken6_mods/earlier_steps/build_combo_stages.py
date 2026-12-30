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
a.i(35,'v1','s2',76);a.branch(5,'v0','v1','hide');a.jump(0x089139ec)
a.label('ghost');a.i(35,'v0','s2',628);a.branch(5,'v0','z','hide');a.i(35,'v0','s3',628);a.branch(4,'v0','z','hide');a.jump(0x089139ec)
# Reproduce displaced display flag check and its original delay-slot ra load.
a.label('original');a.i(35,'v0','s1',4);a.i(35,'ra','sp',52);a.branch(4,'v0','z','hidden_return');a.jump(0x08913964)
a.label('hide');a.i(35,'ra','sp',52);a.label('hidden_return');a.jump(0x08913974)
code=a.done();off=0x08913958-D
expected=bytes.fromhex('0400228e05004010');assert b[off:off+8]==expected,b[off:off+8].hex()
b[off:off+8]=struct.pack('<II',0x08000000|((BASE>>2)&0x3ffffff),0)
assert len(b)<BASE-D;b.extend(bytes(BASE-D-len(b)));b.extend(code);struct.pack_into('<II',b,68,len(b)-4120,len(b)-4120)
report={'status':'EXPERIMENTAL - display rendering and multiplayer side mapping require live verification','sha256':hashlib.sha256(b).hexdigest(),'size':len(b),'combo_hook':'0x08913958','payload':hex(BASE),'modes':{'8':'Ghost Battle observed','16':'Multiplayer observed'},'display':'native Practice renderer, native position; no counter/gameplay/network writes','removed_stage_ids':[3,4,8,9,10,11,16,17],'removed_stage_names':['Cemetery','City After Dark','Noh Theater','Fallen Colony','Urban War Zone',"Gargoyle's Perch",'Lightning Storm','Tunnel Disaster'],'stage_ids':m.stages,'base_stage_changes':m.patches}
if __name__=='__main__':
 pathlib.Path('work/combo-stages-eboot.bin').write_bytes(b);pathlib.Path('work/combo-stages-manifest.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
