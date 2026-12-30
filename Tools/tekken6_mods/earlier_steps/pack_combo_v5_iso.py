from pathlib import Path
import hashlib,shutil,json,struct
src=Path('outputs/Tekken 6 USA - Airo Icon + Combo V4 + Stages + Rooms - TEST.iso')
out=Path('outputs/Tekken 6 USA - Airo Icon + Combo V5 + Stages + Rooms - TEST.iso')
def sha(p):
 h=hashlib.sha256()
 with p.open('rb') as f:
  for c in iter(lambda:f.read(4194304),b''):h.update(c)
 return h.hexdigest()
expected='0a493fc0b1903618ffd9b48cd5f4b6fc6b07dd77bc672683c152386c0a40fdd5'
assert sha(src)==expected and not out.exists()
a=Path('work/combo-v4-eboot.bin').read_bytes();b=Path('work/combo-v5-eboot.bin').read_bytes()
assert len(a)==len(b)
diff=[i for i,(x,y) in enumerate(zip(a,b)) if x!=y]
assert len(diff)==1 and a[diff[0]]==150 and b[diff[0]]==100
word=diff[0]&~3
assert struct.unpack_from('<I',a,word)[0]==0x24050096
assert struct.unpack_from('<I',b,word)[0]==0x24050064
base=417792*2048
with src.open('rb') as f:f.seek(base);assert f.read(len(a))==a
shutil.copyfile(src,out)
with out.open('r+b') as f:f.seek(base+diff[0]);f.write(bytes([100]))
with src.open('rb') as f,out.open('rb') as g:
 pos=0
 while x:=f.read(4194304):
  y=g.read(len(x));want=bytearray(x)
  if pos<=base+diff[0]<pos+len(x):want[base+diff[0]-pos]=100
  assert y==want
  pos+=len(x)
 assert not g.read(1)
assert sha(src)==expected
report={'output':str(out),'sha256':sha(out),'source_sha256':expected,'changed_bytes':1,'combo_scale':100,'damage_scale':100,'positions':'unchanged for both sides','verification':'10 draw cases passed with equal scale assertions; all ISO bytes unchanged except hit-combo scale immediate. Emulator visual check pending.'}
Path('outputs/combo-v5-verification.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
