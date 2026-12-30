"""Prepare reversible EBOOT-only import metadata; never modify/build an ISO.

GetParameter lets the final adapter verify the actual joined ad-hoc group,
rather than trusting the requested name in Tekken's connection object.
"""
from pathlib import Path
import hashlib,json,struct

HERE=Path(__file__).resolve().parent
SOURCE=HERE/'tekken6-test37-eboot.bin'
EXPECTED='e45003fb9bd81fd5e4c8ad9c479b20745820cc691be7c263b6762a0f4df4e36a'
DELTA=0x08803000
STUBS=0x08C7F000
NIDS=0x08C7F100
NEW_NID=0xDED9D28E

def prepare(original):
    assert hashlib.sha256(original).hexdigest()==EXPECTED
    u=lambda offset:struct.unpack_from('<I',original,offset)[0]
    h=lambda offset:struct.unpack_from('<H',original,offset)[0]
    phoff=u(28);assert h(44)==1
    header=struct.unpack_from('<8I',original,phoff)
    assert header[0]==1 and header[2]-header[1]==DELTA
    module=header[3]&0x7FFFFFFF
    cursor,end=u(module+44)-DELTA,u(module+48)-DELTA
    while cursor<end:
        name_at=u(cursor)-DELTA
        name=original[name_at:original.index(0,name_at)].decode('ascii')
        length=original[cursor+8]*4;assert length>=20
        if name=='sceNetAdhocctl':break
        cursor+=length
    else:raise ValueError('Native ad-hoc library missing')
    count=h(cursor+10);old_nids=u(cursor+12);old_stubs=u(cursor+16)
    identifiers=list(struct.unpack_from('<'+'I'*count,original,old_nids-DELTA))
    assert count==9 and NEW_NID not in identifiers and len(set(identifiers))==count
    all_nids=sorted([*identifiers,NEW_NID])
    new_end=NIDS+4*len(all_nids)
    assert old_stubs+count*8<=DELTA+len(original)<STUBS
    assert STUBS+8*len(all_nids)<=NIDS
    result=bytearray(original)+bytearray(new_end-DELTA-len(original))
    changes=[]
    def change(offset,after,name):
        before=bytes(result[offset:offset+len(after)])
        result[offset:offset+len(after)]=after
        changes.append({'name':name,'file_offset':offset,'before':before.hex(),'after':after.hex()})
    for index,nid in enumerate(identifiers):
        target=STUBS+8*all_nids.index(nid)
        # Keep every old call address valid with a tail jump to its new stub.
        instruction=0x08000000|((target>>2)&0x03FFFFFF)
        change(old_stubs-DELTA+8*index,struct.pack('<II',instruction,0),f'original import {nid:08X}')
    for index,nid in enumerate(all_nids):
        change(STUBS-DELTA+index*8,struct.pack('<II',0x03E00008,0),f'loader stub {nid:08X}')
    change(NIDS-DELTA,struct.pack('<'+'I'*len(all_nids),*all_nids),'extended NID table')
    change(cursor+10,struct.pack('<HII',len(all_nids),NIDS,STUBS),'existing library metadata')
    size=new_end-header[2]
    change(phoff+16,struct.pack('<II',size,size),'extended original load segment')
    manifest={'source_eboot_sha256':EXPECTED,'preview_eboot_sha256':hashlib.sha256(result).hexdigest(),
              'purpose':'Import-extension preparation only; no room controller or native feature hooks installed',
              'library_entry_file_offset':cursor,'original_count':count,'new_count':len(all_nids),
              'original_nids':identifiers,'extended_nids':all_nids,
              'new_api':'sceNetAdhocctlGetParameter','new_nid':f'{NEW_NID:08X}',
              'new_api_stub':f'{STUBS+8*all_nids.index(NEW_NID):08X}',
              'new_load_end':f'{new_end:08X}','original_size':len(original),'changes':changes,
              'iso_modified':False,'native_loader_execution_verified':False}
    return bytes(result),manifest

if __name__=='__main__':
    result,manifest=prepare(SOURCE.read_bytes())
    (HERE/'parameter-import-preview-eboot.bin').write_bytes(result)
    (HERE/'parameter-import-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({k:v for k,v in manifest.items()if k not in ('changes','original_nids','extended_nids')},indent=2))
