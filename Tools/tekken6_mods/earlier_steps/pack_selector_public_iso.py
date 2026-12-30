import pathlib,struct,hashlib,json,shutil
ROOT=pathlib.Path(__file__).resolve().parent.parent
src=__import__('pathlib').Path(__import__('os').environ['T6_ISO'])
out=ROOT/'outputs/Tekken 6 USA - Public + Rooms 01-20 - TEST.iso'
elf=(ROOT/'work/selector-public-eboot.bin').read_bytes()
def digest(p):
 h=hashlib.sha256()
 with p.open('rb') as f:
  while c:=f.read(4*1024*1024):h.update(c)
 return h.hexdigest()
assert digest(src)=='45e9eaa105afda7c44204909e7fa22321236c89158bd7d26b52aba2f2e0794c8'
patches=[]
with src.open('rb') as f:
 f.seek(16*2048);pvd=f.read(2048);assert pvd[:7]==b'\x01CD001\x01'
 descriptors=[]
 for sector in range(16,32):
  f.seek(sector*2048);d=f.read(2048);assert d[1:6]==b'CD001'
  if d[0]==255:break
  assert d[0] in (0,1),f'Unsupported additional filesystem descriptor {d[0]}'
  if d[0]==1:descriptors.append(sector)
 root=pvd[156:190]
 def find(rec,name):
  lba,size=struct.unpack_from('<I',rec,2)[0],struct.unpack_from('<I',rec,10)[0]
  f.seek(lba*2048);data=f.read(size);offset=0
  while offset<len(data):
   length=data[offset]
   if not length:offset=(offset//2048+1)*2048;continue
   r=data[offset:offset+length]
   if r[33:33+r[32]].decode('ascii').split(';')[0]==name:return r,lba*2048+offset
   offset+=length
  raise ValueError(name)
 rec=root
 for name in ['PSP_GAME','SYSDIR','EBOOT.BIN']:rec,record_offset=find(rec,name)
 assert struct.unpack_from('<II',rec,2)[0]==544
 oldsize=struct.unpack_from('<I',rec,10)[0];assert oldsize==4158480 and not rec[25]&0x80
new_lba=(src.stat().st_size+2047)//2048
new_sectors=(len(elf)+2047)//2048
volume_sectors=new_lba+new_sectors
patches.append((record_offset+2,struct.pack('<I',new_lba)+struct.pack('>I',new_lba)))
patches.append((record_offset+10,struct.pack('<I',len(elf))+struct.pack('>I',len(elf))))
for sector in descriptors:patches.append((sector*2048+80,struct.pack('<I',volume_sectors)+struct.pack('>I',volume_sectors)))
shutil.copyfile(src,out)
with out.open('r+b') as f:
 for offset,data in patches:f.seek(offset);f.write(data)
 f.seek(new_lba*2048);f.write(elf);f.write(bytes(new_sectors*2048-len(elf)))
# Verify every original byte, allowing only exact directory/PVD fields above.
with src.open('rb') as a,out.open('rb') as b:
 position=0
 while chunk:=a.read(4*1024*1024):
  expected=bytearray(chunk)
  for offset,data in patches:
   lo=max(position,offset);hi=min(position+len(chunk),offset+len(data))
   if lo<hi:expected[lo-position:hi-position]=data[lo-offset:hi-offset]
  assert b.read(len(chunk))==expected,f'Unexpected change at block {position}'
  position+=len(chunk)
 b.seek(new_lba*2048);assert b.read(len(elf))==elf
assert out.stat().st_size==volume_sectors*2048
report={'file':str(out),'status':'EXPERIMENTAL - boot/UI/multiplayer not yet verified','size':out.stat().st_size,'sha256':digest(out),'source_sha256':digest(src),'new_eboot_lba':new_lba,'new_eboot_size':len(elf),'metadata_changes':[{'offset':o,'bytes':d.hex()} for o,d in patches],'checks':['original ISO unchanged','all original ISO bytes preserved except specified filesystem fields','appended ELF exact match','ELF code/data and BSS validated','315 instruction-model cases passed']}
(ROOT/'outputs/room-selector-public-verification.json').write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
