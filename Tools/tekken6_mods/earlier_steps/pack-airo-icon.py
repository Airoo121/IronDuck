from pathlib import Path
import hashlib,shutil,struct,json
src=Path('outputs/Tekken 6 USA - Combo Display V4 + Revised Stages + Rooms - TEST.iso')
dst=Path('outputs/Tekken 6 USA - Airo Icon + Combo V4 + Stages + Rooms - TEST.iso')
def sha(p):
 h=hashlib.sha256()
 with p.open('rb') as f:
  for c in iter(lambda:f.read(4*1024*1024),b''):h.update(c)
 return h.hexdigest()
before=sha(src)
assert before=='27c40021dfb28a01c353635a25f28956d379281967b74601e5da538e1210bbe3'
assert not dst.exists()
icon=Path('outputs/ICON0.PNG').read_bytes();old=Path('work/original-icon0.png').read_bytes()
start=55344*2048;record=47200
assert len(icon)<=len(old)
with src.open('rb') as f:
 f.seek(start);assert f.read(len(old))==old
 f.seek(record+2);assert struct.unpack('<I',f.read(4))[0]==55344
 f.seek(record+10);assert struct.unpack('<I',f.read(4))[0]==len(old)
shutil.copyfile(src,dst)
with dst.open('r+b') as f:
 f.seek(start);f.write(icon+bytes(len(old)-len(icon)))
 f.seek(record+10);f.write(struct.pack('<I',len(icon))+struct.pack('>I',len(icon)))
# Verify every byte outside the icon data and its directory length remains identical.
allowed=[(record+10,record+18),(start,start+len(old))]
with src.open('rb') as a,dst.open('rb') as b:
 offset=0
 while True:
  x=a.read(4*1024*1024);y=b.read(len(x))
  if not x:assert not b.read(1);break
  xx=bytearray(x);yy=bytearray(y)
  for lo,hi in allowed:
   l=max(lo,offset)-offset;r=min(hi,offset+len(x))-offset
   if l<r:xx[l:r]=yy[l:r]=bytes(r-l)
  assert xx==yy,offset
  offset+=len(x)
assert sha(src)==before
report={'source':str(src),'output':str(dst),'source_sha256':before,'output_sha256':sha(dst),'icon_size':[144,80],'icon_bytes':len(icon),'verification':'All bytes outside ICON0.PNG data and its directory length fields are unchanged. Source ISO unchanged. Emulator icon appearance not checked.'}
Path('outputs/airo-icon-verification.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
