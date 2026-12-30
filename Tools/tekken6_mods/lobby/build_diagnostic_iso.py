"""Build a reversible TEST37 derivative with observation hooks only.

Private room switching is deliberately disabled in this diagnostic artifact.
The original ISO is verified and never opened for writing.
"""
from pathlib import Path
import hashlib,json,os,shutil,struct
from prepare_parameter_import import prepare,EXPECTED as EXPECTED_EBOOT,DELTA

HERE=Path(__file__).resolve().parent
SOURCE=Path(__import__('os').environ['T6_LOBBY_BASE_ISO'])
DESTINATION=Path(__import__('os').environ['T6_OUTPUT_ISO'])
SOURCE_SHA='4747bab861c6082ffba4b1f74571e657e998f8646ee20e219ef8a748fbaf1c93'
SECTOR=2048
HOOKS={0x08BBFF98:(0x08A072D8,'t6_probe_root_update_eabi'),
       0x08BC0B40:(0x08A0BDA0,'t6_probe_setting_entry_eabi'),
       0x08BBFF54:(0x08A071E8,'t6_probe_root_destructor_a_eabi'),
       0x08BBFF58:(0x08A07260,'t6_probe_root_destructor_b_eabi')}

def digest(path):
    with Path(path).open('rb')as f:return hashlib.file_digest(f,'sha256').hexdigest()
def elf_parts(blob,allocated_end=0x08C7E084,required_symbols=None):
    assert blob[:6]==b'\x7fELF\x01\x01'
    assert struct.unpack_from('<H',blob,18)[0]==8
    shoff=struct.unpack_from('<I',blob,32)[0]
    flags=struct.unpack_from('<I',blob,36)[0]
    assert flags==0x10001001,'Unexpected target CPU/ABI flags'
    size,count,names_index=struct.unpack_from('<3H',blob,46)
    sections=[struct.unpack_from('<10I',blob,shoff+i*size)for i in range(count)]
    n=sections[names_index];names=blob[n[4]:n[4]+n[5]]
    allocated=[];symbols={};functions=[]
    for section in sections:
        name=names[section[0]:names.index(0,section[0])].decode()
        if section[2]&2 and section[5]:
            assert 0x08C70000<=section[3]<section[3]+section[5]<=allocated_end
            data=bytes(section[5])if section[1]==8 else blob[section[4]:section[4]+section[5]]
            allocated.append((name,section[3],data,section[1]))
        if section[1]!=2:continue
        string_section=sections[section[6]]
        strings=blob[string_section[4]:string_section[4]+string_section[5]]
        for offset in range(section[4],section[4]+section[5],section[9]):
            name_at,value,symbol_size,info,other,index=struct.unpack_from('<IIIBBH',blob,offset)
            if not name_at:continue
            symbol_name=strings[name_at:strings.index(0,name_at)].decode()
            assert index!=0 or info>>4==0,f'Unresolved target symbol {symbol_name}'
            if index:symbols[symbol_name]=value
            if index and info&15==2 and symbol_size:
                functions.append({'name':symbol_name,'address':f'{value:08X}','size':symbol_size})
    for name,address in ({'t6_probe_record':0x08C7E000} if required_symbols is None else required_symbols).items():
        assert symbols[name]==address,(name,'Unexpected fixed record address')
    return allocated,symbols,functions

def make_eboot(target_path=None,report_path=None,hooks=None,calls=None,
               allocated_end=0x08C7E084,extra_manifest=None):
    original=(HERE/'tekken6-test37-eboot.bin').read_bytes()
    assert hashlib.sha256(original).hexdigest()==EXPECTED_EBOOT
    target=(target_path or HERE/'native/native_probe-mips.elf').read_bytes()
    target_sha=hashlib.sha256(target).hexdigest()
    report=json.loads((report_path or HERE/'native/native-probe-mips-test-report.json').read_text())
    assert report['passed']and report['elf_sha256']==target_sha
    result,imports=prepare(original);result=bytearray(result)
    allocated,symbols,functions=elf_parts(target,allocated_end)
    patch_sections=[]
    for name,address,data,kind in allocated:
        offset=address-DELTA
        assert len(result)>=offset+len(data)
        assert not any(result[offset:offset+len(data)]),'Payload region is already occupied'
        result[offset:offset+len(data)]=data
        patch_sections.append({'name':name,'address':f'{address:08X}','size':len(data),'type':kind})
    hook_records=[]
    for address,(original_function,symbol)in (HOOKS if hooks is None else hooks).items():
        offset=address-DELTA
        assert struct.unpack_from('<I',result,offset)[0]==original_function
        struct.pack_into('<I',result,offset,symbols[symbol])
        hook_records.append({'pointer_address':f'{address:08X}','before':f'{original_function:08X}',
                      'after':f'{symbols[symbol]:08X}','symbol':symbol})
    for address,(original_function,symbol)in (calls or {}).items():
        before=0x0c000000|((original_function>>2)&0x03ffffff)
        after=0x0c000000|((symbols[symbol]>>2)&0x03ffffff)
        assert ((address+4)^symbols[symbol])&0xf0000000==0
        offset=address-DELTA
        assert struct.unpack_from('<I',result,offset)[0]==before
        assert struct.unpack_from('<I',result,offset+4)[0]==0,'Expected preserved empty delay slot'
        struct.pack_into('<I',result,offset,after)
        hook_records.append({'pointer_address':f'{address:08X}','before':f'{before:08X}',
                            'after':f'{after:08X}','symbol':symbol,'kind':'call',
                            'original_function':f'{original_function:08X}'})
    assert result[:28]==original[:28]and result[32:52]==original[32:52]
    # The PSP EABI/module identity is retained; only the existing PT_LOAD
    # extent changes. All bytes belonging to TEST37's display helpers remain.
    assert result[0x08C60000-DELTA:len(original)]==original[0x08C60000-DELTA:]
    changes=[];start=None
    padded=original+bytes(len(result)-len(original))
    for i,(before,after)in enumerate(zip(padded,result)):
        if before!=after:
            if start is None:start=i
        elif start is not None:
            changes.append({'offset':start,'before':padded[start:i].hex(),'after':result[start:i].hex()});start=None
    if start is not None:changes.append({'offset':start,'before':padded[start:].hex(),'after':result[start:].hex()})
    manifest={'purpose':'Diagnostic callbacks and actual-group API check; private room switching disabled',
              'room_switch_enabled':False,'source_eboot_sha256':EXPECTED_EBOOT,
              'candidate_eboot_sha256':hashlib.sha256(result).hexdigest(),
              'target_elf_sha256':target_sha,'functions':functions,'original_eboot_size':len(original),
              'candidate_eboot_size':len(result),'hooks':hook_records,'payload_sections':patch_sections,
              'import_changes':imports,'eboot_changes':changes,
              'probe_record_address':'08C7E000','probe_record_bytes':132}
    if extra_manifest:manifest.update(extra_manifest)
    return bytes(result),manifest

def inspect_iso(stream):
    descriptors=[];primary=None
    for sector in range(16,32):
        stream.seek(sector*SECTOR);data=stream.read(SECTOR)
        assert data[1:7]==b'CD001\x01'
        descriptors.append((sector,data))
        if data[0]==1:primary=(sector,data)
        assert data[0]!=2,'Supplementary directory needs explicit mirrored extent updates'
        if data[0]==255:break
    assert primary
    files=[]
    def walk(record,prefix):
        lba=struct.unpack_from('<I',record,2)[0];size=struct.unpack_from('<I',record,10)[0]
        assert lba==struct.unpack_from('>I',record,6)[0]and size==struct.unpack_from('>I',record,14)[0]
        stream.seek(lba*SECTOR);data=stream.read(size);offset=0
        while offset<len(data):
            length=data[offset]
            if not length:offset=(offset//SECTOR+1)*SECTOR;continue
            item=data[offset:offset+length];name=item[33:33+item[32]]
            if name not in (b'\x00',b'\x01'):
                path=prefix+'/'+name.decode('ascii').split(';')[0]
                if item[25]&2:walk(item,path)
                else:
                    assert not item[25]&0x80,'Multi-extent files not supported by this builder'
                    files.append({'path':path,'record_offset':lba*SECTOR+offset,
                                  'lba':struct.unpack_from('<I',item,2)[0],
                                  'size':struct.unpack_from('<I',item,10)[0]})
            offset+=length
    walk(primary[1][156:190],'')
    return descriptors,files

def build(source=SOURCE,destination=DESTINATION,artifact_stem='diagnostic',make=make_eboot):
    assert digest(source)==SOURCE_SHA,'Source ISO differs from preserved TEST37'
    executable,manifest=make()
    with source.open('rb')as stream:descriptors,files=inspect_iso(stream)
    target=[f for f in files if f['path']=='/PSP_GAME/SYSDIR/EBOOT.BIN']
    assert len(target)==1;target=target[0]
    assert target['size']==manifest['original_eboot_size']
    assert (target['lba']*SECTOR+target['size']+SECTOR-1)//SECTOR*SECTOR==source.stat().st_size
    assert all(f['lba']<target['lba']for f in files if f is not target and f['size'])
    with source.open('rb')as stream:
        stream.seek(target['lba']*SECTOR+target['size'])
        assert not any(stream.read()),'Nonzero original trailing bytes need explicit preservation'
    if destination.exists():raise FileExistsError(f'Preserving existing file: {destination}')
    temporary=destination.with_suffix('.iso.partial')
    if temporary.exists():raise FileExistsError(f'Preserving prior unfinished build: {temporary}')
    if shutil.disk_usage(destination.parent).free<source.stat().st_size+2*len(executable):
        raise OSError('Insufficient space for source-preserving candidate')
    new_size=(target['lba']*SECTOR+len(executable)+SECTOR-1)//SECTOR*SECTOR
    metadata_changes=[]
    def edit(stream,offset,after,name):
        stream.seek(offset);before=stream.read(len(after));stream.seek(offset);stream.write(after)
        metadata_changes.append({'offset':offset,'before':before.hex(),'after':after.hex(),'name':name})
    shutil.copyfile(source,temporary)
    with temporary.open('r+b')as stream:
        edit(stream,target['record_offset']+10,struct.pack('<I',len(executable))+struct.pack('>I',len(executable)),
             'EBOOT directory file size, both endian copies')
        for sector,data in descriptors:
            if data[0]==1:
                edit(stream,sector*SECTOR+80,struct.pack('<I',new_size//SECTOR)+struct.pack('>I',new_size//SECTOR),
                     'ISO volume sector count, both endian copies')
        stream.seek(target['lba']*SECTOR);stream.write(executable)
        stream.write(bytes(new_size-stream.tell()));stream.truncate(new_size);stream.flush();os.fsync(stream.fileno())
    with temporary.open('rb')as stream:
        new_descriptors,new_files=inspect_iso(stream)
        new_target=next(f for f in new_files if f['path']==target['path'])
        assert new_target['lba']==target['lba']and new_target['size']==len(executable)
        assert [f for f in files if f['path']!=target['path']]==[f for f in new_files if f['path']!=target['path']]
        stream.seek(target['lba']*SECTOR);assert stream.read(len(executable))==executable
    assert digest(source)==SOURCE_SHA,'Unexpected source modification'
    manifest.update({'source_iso':str(source),'candidate_iso':str(destination),
                     'source_iso_sha256':SOURCE_SHA,'candidate_iso_sha256':digest(temporary),
                     'source_iso_size':source.stat().st_size,'candidate_iso_size':new_size,
                     'eboot_lba':target['lba'],'iso_metadata_changes':metadata_changes,
                     'source_iso_unchanged':True,'other_file_entries_unchanged':True,
                     'native_ppsspp_loader_verified':False,'live_multiplayer_verified':False})
    # On Windows rename refuses an existing destination. Never replace a user
    # file that appeared during the build.
    os.rename(temporary,destination)
    (HERE/(artifact_stem+'-iso-manifest.json')).write_text(json.dumps(manifest,indent=2)+'\n')
    (HERE/(artifact_stem+'-eboot.bin')).write_bytes(executable)
    print(json.dumps({k:manifest[k]for k in ('candidate_iso','candidate_iso_sha256','candidate_iso_size',
                                           'room_switch_enabled','source_iso_unchanged')},indent=2))
if __name__=='__main__':build()
