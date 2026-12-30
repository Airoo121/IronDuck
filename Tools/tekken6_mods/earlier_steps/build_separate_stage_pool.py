from pathlib import Path
import hashlib,struct,shutil,json
root=Path.cwd();src=root/'outputs/Tekken 6 V5 - Practice Pool Fix TEST 04.iso';dst=root/'outputs/Tekken 6 V5 - Separate Stage Pool TEST 07.iso'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
expected='8160a4f47ff82b01e69e3e7e271fe61e398c202245641980b1fe3f01c139496d'
assert sha(src)==expected and not dst.exists()
o=417792*2048+0x08B92658-0x08803000
with src.open('rb') as f:
 f.seek(o);assert struct.unpack('<3I',f.read(12))==(0x120000,)*3
shutil.copyfile(src,dst)
with dst.open('r+b') as f:f.seek(o+4);f.write(struct.pack('<2I',0x1c0000,0x1c0000))
changes=[]
with src.open('rb') as a,dst.open('rb') as b:
 pos=0
 while True:
  x=a.read(4*1024*1024);y=b.read(len(x));assert len(x)==len(y)
  if not x:break
  if x!=y:changes.extend(pos+i for i,(v,w) in enumerate(zip(x,y)) if v!=w)
  pos+=len(x)
assert changes==[o+6,o+10]
assert sha(src)==expected
report={'output':str(dst),'sha256':sha(dst),'source_sha256':expected,'changed_byte_offsets':changes,'stage_pool_bytes':[0x120000,0x1c0000,0x1c0000],'native_allocation_routes_retained':True,'boot_pool_unchanged':True,'runtime_verified':False,'evidence':'TEST06 Noh MP primary stage completed but fighter resource 1958 size1899232 waits in allocation mode6 with null buffer. StageTaskstate5 and activeflow172 wait for fighter readiness. TEST07 starts from04, increases only MP/Practice stage pools, omits06 alternate-pool hook.','required_tests':['fresh boot/main menu','Noh Theater Practice','Noh Theater multiplayer on PC and Android with same07','rematch','other restored stages'],'features_retained':'V5 rooms/public lobby/icon/combo plus restored stages and Practice selector; rank/punish/counter not yet added'}
(root/'outputs/separate-stage-pool-test-07.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
