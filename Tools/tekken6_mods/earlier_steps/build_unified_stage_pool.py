from pathlib import Path
import hashlib,json,struct,shutil
root=Path.cwd();src=root/'outputs/Tekken 6 V5 - Stage Heap Reservation TEST 09.iso';dst=root/'outputs/Tekken 6 V5 - Unified Stage Pool TEST 10.iso'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(src)=='0924f03b01daa35f0ffb18ca0d1860025ffe15188dfa51aad0510a756f9d4fcf' and not dst.exists()
start=417792*2048;o=start+0x08B92658-0x08803000
with src.open('rb') as f:
 f.seek(o);assert struct.unpack('<3I',f.read(12))==(0x120000,0x1c0000,0x1c0000)
 f.seek(start+0x08BDBC4C-0x08803000);assert struct.unpack('<I',f.read(4))[0]==0x4440
shutil.copyfile(src,dst)
with dst.open('r+b') as f:f.seek(o);f.write(struct.pack('<I',0x1c0000))
changes=[]
with src.open('rb') as a,dst.open('rb') as b:
 pos=0
 while True:
  x=a.read(4*1024*1024);y=b.read(len(x));assert len(x)==len(y)
  if not x:break
  if x!=y:changes.extend(pos+i for i,(v,w) in enumerate(zip(x,y)) if v!=w)
  pos+=len(x)
assert changes==[o+2]
sizes=json.loads((root/'outputs/combined-stage-pool-test-05.json').read_text())['stage_resource_sizes'];assert all(s['combined_bytes']+0x20000<0x1c0000 for s in sizes.values())
report={'output':str(dst),'sha256':sha(dst),'changed_byte_offsets':changes,'stage_pool_sizes':[0x1c0000]*3,'main_heap_kib':0x4440,'evidence':'TEST09 capture mode6 Practice, stage8, stage taskstate3, allocator mode0 pool0x120000 allocated successfully. Mainresource1667 size1142912 remains buffer0 while pool has3allocations. TEST10 grows active mode0 pool as well; actual OS heap reservation remains reduced.','comparison_to_TEST05':'TEST05 grew all stage pools without reducing actual UserSbrk reservation; TEST10 includes TEST09 reservation correction.','size_checks':len(sizes),'runtime_verified':False,'all_stages_verified':False,'required_checks':['fresh boot and main menu','Noh Theater Practice movement','Noh Theater multiplayer bothdevices','rematch','regression on previously workingstages']}
(root/'outputs/unified-stage-pool-test-10.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
