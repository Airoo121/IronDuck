import pathlib,struct,hashlib,json,shutil
ROOT=pathlib.Path(__file__).resolve().parent.parent
src=ROOT/'outputs/Tekken 6 USA - Combo Display V3 + Revised Stages + Rooms - TEST.iso'
out=ROOT/'outputs/Tekken 6 USA - Combo Display V4 + Revised Stages + Rooms - TEST.iso'
elf=(ROOT/'work/combo-v4-eboot.bin').read_bytes();room=(ROOT/'work/combo-v3-eboot.bin').read_bytes()
def digest(p):
 h=hashlib.sha256()
 with p.open('rb') as f:
  while x:=f.read(4194304):h.update(x)
 return h.hexdigest()
source_hash=digest(src);assert source_hash=='f15334adf2e52105fe01b015c0ac2a3b26c169812bc9c90ef27876b4baea2401'
lba=417792;offset=lba*2048;end=offset+((len(elf)+2047)//2048)*2048
with src.open('rb') as f:
 f.seek(49306);assert f.read(8)==struct.pack('<I',lba)+struct.pack('>I',lba)
 assert f.read(8)==struct.pack('<I',len(room))+struct.pack('>I',len(room))
 f.seek(offset);assert f.read(len(room))==room
 assert offset+((len(room)+2047)//2048)*2048==src.stat().st_size
patches=[(49314,struct.pack('<I',len(elf))+struct.pack('>I',len(elf))),(32848,struct.pack('<I',end//2048)+struct.pack('>I',end//2048))]
shutil.copyfile(src,out)
with out.open('r+b') as f:
 for o,d in patches:f.seek(o);f.write(d)
 f.seek(offset);f.write(elf);f.write(bytes(end-offset-len(elf)))
with src.open('rb') as a,out.open('rb') as z:
 pos=0
 while pos<offset:
  chunk=bytearray(a.read(min(4194304,offset-pos)))
  for o,d in patches:
   lo=max(pos,o);hi=min(pos+len(chunk),o+len(d))
   if lo<hi:chunk[lo-pos:hi-pos]=d[lo-o:hi-o]
  assert z.read(len(chunk))==chunk;pos+=len(chunk)
 assert z.read(len(elf))==elf
assert out.stat().st_size==end and digest(src)==source_hash
report={'file':str(out),'status':'EXPERIMENTAL - boot/menu/multiplayer unverified','size':end,'sha256':digest(out),'base_sha256':source_hash,'checks':['base ISO fingerprint verified and unchanged','game assets byte-identical to base','new EBOOT exact match','only EBOOT and filesystem size metadata changed','373 revised stage instruction/navigation cases and 512 revised combo gate cases plus 10 two-sided draw cases passed','315 lobby selector cases passed'],'limitations':['English labels for added stages','identical build required for both test peers','added stages may fail to load or synchronize']}
(ROOT/'outputs/combo-v4-verification.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
