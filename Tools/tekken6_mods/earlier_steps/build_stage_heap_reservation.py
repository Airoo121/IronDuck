from pathlib import Path
import hashlib,struct,shutil,json
root=Path.cwd();src=root/'outputs/Tekken 6 V5 - Separate Stage Pool TEST 07.iso';dst=root/'outputs/Tekken 6 V5 - Stage Heap Reservation TEST 09.iso'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
assert sha(src)=='b900be70527ec334c4ab191b45033982c4cc5ca573a0819469561b9184647ec2'
assert not dst.exists()
start=417792*2048;off=start+0x08BDBC4C-0x08803000
with src.open('rb') as f:
 f.seek(off);assert struct.unpack('<I',f.read(4))[0]==0x4700
 f.seek(start+0x0887B16C-0x08803000);assert struct.unpack('<I',f.read(4))[0]==0x3c04ffde
# UserSbrk reserves heap_size_kib << 10 through the PSP partition allocator.
# Reduce the actual OS allocation, and let the native internal budgeting follow.
old=0x4700;new=0x4440;assert (old-new)*1024==0xb0000
shutil.copyfile(src,dst)
with dst.open('r+b') as f:f.seek(off);f.write(struct.pack('<I',new))
changed=[]
with src.open('rb') as a,dst.open('rb') as b:
 pos=0
 while True:
  x=a.read(4*1024*1024);y=b.read(len(x));assert len(x)==len(y)
  if not x:break
  if x!=y:changed.extend(pos+i for i,(v,w) in enumerate(zip(x,y)) if v!=w)
  pos+=len(x)
assert changed==[off,off+1]
report={'output':str(dst),'sha256':sha(dst),'changed_offsets':changed,'heap_size_kib_before':old,'heap_size_kib_after':new,'OS_reservation_freed_bytes':0xb0000,'stage_pool_sizes':[0x120000,0x1c0000,0x1c0000],'TEST08_internal_only_patch_removed':True,'evidence':'TEST08 live code instruction active, internal shared pool reduced to0x820000 but UserSbrk allocation still0x11c0000. FPLcreation returns0x80020190; stagepreload1666 null. 08B787F0..08B78830 reads08BDBC4C, shifts10 and allocates user partition with that size.','static_verified':True,'runtime_verified':False,'all_stages_verified':False,'risk':'Smaller main reservation can limit peak shared-pool usage; must verify heavy stages, fighters, rematches. No network readiness bypass.'}
(root/'outputs/stage-heap-reservation-test-09.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
