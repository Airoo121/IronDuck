"""Package the production controller and exact reversible TEST37 network hooks.

This is an experimental bilateral protocol: both players need this ISO.
CPU/structural tests do not establish actual stock PPSSPP multiplayer success.
"""
from pathlib import Path
import hashlib,json,struct
from build_diagnostic_iso import HERE,SOURCE,build,elf_parts
from prepare_parameter_import import prepare,DELTA,EXPECTED

DESTINATION=Path(__import__('os').environ['T6_OUTPUT_ISO'])
HOOKS={
 0x08BBFF98:(0x08A072D8,'t6_adapter_root_update_eabi'),
 0x08BBFF54:(0x08A071E8,'t6_adapter_root_destructor_a_eabi'),
 0x08BBFF58:(0x08A07260,'t6_adapter_root_destructor_b_eabi'),
 0x08BC0B40:(0x08A0BDA0,'t6_adapter_setting_entry_eabi'),
 0x08BC0B44:(0x08A0A76C,'t6_adapter_setting_exit_eabi'),
 0x08BC0B48:(0x08A10368,'t6_adapter_setting_update_eabi'),
 0x08BC0B4C:(0x08A0A5D8,'t6_adapter_setting_draw_eabi'),
 0x08BC1590:(0x08A11388,'t6_adapter_rematch_update_eabi'),
 0x08BBF2E8:(0x08A0054C,'t6_adapter_alive_eabi'),
 0x08BBF548:(0x08A01E98,'t6_adapter_matching_eabi'),
 0x08BBF5D8:(0x08A02390,'t6_adapter_service_eabi')}
# Calls retain their EXACT native delay slot, including pool store and peer.
CALLS={
 0x0889B610:(0x089BC078,'t6_adapter_frame_eabi',0),
 0x089FF544:(0x08B89140,'t6_eabi_native_create',0x02202821),
 0x089FF4EC:(0x08B89158,'t6_eabi_native_send',0x240A0001),
 0x089FF388:(0x08B89160,'t6_eabi_native_recv',0xAFB10004),
 0x089BE2AC:(0x089B6E5C,'t6_adapter_pool_hook',0xAEF60078),
 0x089C0098:(0x089C0400,'t6_native_packet_begin_hook',0x02C02021),
 0x089FD964:(0x08B89150,'t6_adapter_adhoc_term_eabi',0x00000000),
 0x089FDAB4:(0x08B89150,'t6_adapter_adhoc_term_eabi',0x38500001)}
JUMPS={
 0x089C0738:((0xAC640008,0x8CA20024),'t6_native_birth_hook'),
 0x089C010C:((0x24040001,0x8E220008),'t6_native_message_hook'),
 0x08A07A30:((0x93A30006,0x03A02021),'t6_parent_health_hook'),
 0x08A074A8:((0x93A20006,0x28420007),'t6_root_health_hook')}

def make_private_eboot():
    original=(HERE/'tekken6-test37-eboot.bin').read_bytes()
    assert hashlib.sha256(original).hexdigest()==EXPECTED
    target=(HERE/'native/native_adapter-mips.elf').read_bytes()
    target_sha=hashlib.sha256(target).hexdigest()
    for filename in ('native-adapter-mips-test-report.json','adapter-hooks-mips-test-report.json'):
        checked=json.loads((HERE/'native'/filename).read_text())
        assert checked['passed'] and checked['elf_sha256']==target_sha,filename
    sections,symbols,functions=elf_parts(target,0x08C7F000,{'t6_adapter_record':0x08C7ED00})
    assert 't6_port_send' in symbols and 't6_runtime_bind' in symbols
    assert not any(name.startswith('t6_test_') for name in symbols)
    result,imports=prepare(original);result=bytearray(result)
    end=max(DELTA+len(result),max(a+len(data)for _,a,data,_ in sections))
    assert end==0x08C7F128
    result.extend(bytes(end-DELTA-len(result)))
    phoff=struct.unpack_from('<I',result,28)[0]
    segment_start=struct.unpack_from('<I',result,phoff+8)[0]
    before=bytes(result[phoff+16:phoff+24])
    after=struct.pack('<II',end-segment_start,end-segment_start)
    result[phoff+16:phoff+24]=after
    extent_edit={'file_offset':phoff+16,'before':before.hex(),'after':after.hex(),
                 'name':'Unified controller load extent after import preparation'}
    payload=[]
    for name,address,data,kind in sections:
        assert 0x08C70000<=address<address+len(data)<=0x08C7F000
        offset=address-DELTA
        assert not any(result[offset:offset+len(data)]),'New payload overlaps preserved data'
        result[offset:offset+len(data)]=data
        payload.append({'name':name,'address':f'{address:08X}','size':len(data),'type':kind})
    hooks=[]
    def edit(address,before,after,symbol,kind):
        offset=address-DELTA
        assert bytes(result[offset:offset+len(before)])==before,(hex(address),'Source hook bytes differ')
        result[offset:offset+len(after)]=after
        hooks.append({'pointer_address':f'{address:08X}','before':before.hex(),
                      'after':after.hex(),'symbol':symbol,'kind':kind,'bytes':len(before)})
    for address,(old,symbol)in HOOKS.items():
        edit(address,struct.pack('<I',old),struct.pack('<I',symbols[symbol]),symbol,'pointer')
    for address,(old,symbol,delay)in CALLS.items():
        assert struct.unpack_from('<I',result,address+4-DELTA)[0]==delay,(hex(address),'Delay slot differs')
        assert ((address+4)^symbols[symbol])&0xf0000000==0
        edit(address,struct.pack('<I',0x0c000000|((old>>2)&0x03ffffff)),
             struct.pack('<I',0x0c000000|((symbols[symbol]>>2)&0x03ffffff)),symbol,'call')
    for address,(old,symbol)in JUMPS.items():
        assert ((address+4)^symbols[symbol])&0xf0000000==0
        edit(address,struct.pack('<2I',*old),
             struct.pack('<2I',0x08000000|((symbols[symbol]>>2)&0x03ffffff),0),symbol,'jump')
    assert result[:28]==original[:28]and result[32:52]==original[32:52]
    assert result[0x08C60000-DELTA:len(original)]==original[0x08C60000-DELTA:]
    changes=[];start=None;padded=original+bytes(len(result)-len(original))
    for i,(before,after)in enumerate(zip(padded,result)):
        if before!=after:
            if start is None:start=i
        elif start is not None:
            changes.append({'offset':start,'before':padded[start:i].hex(),'after':result[start:i].hex()});start=None
    if start is not None:changes.append({'offset':start,'before':padded[start:].hex(),'after':result[start:].hex()})
    return bytes(result),{
      'purpose':'Experimental automatic bilateral private group after native invitation; original rematch and full native return cleanup',
      'room_switch_enabled':True,'experimental':True,'both_devices_require_this_iso':True,
      'source_eboot_sha256':EXPECTED,'candidate_eboot_sha256':hashlib.sha256(result).hexdigest(),
      'target_elf_sha256':target_sha,'original_eboot_size':len(original),'candidate_eboot_size':len(result),
      'functions':functions,'symbols':{k:f'{v:08X}' for k,v in symbols.items() if k.startswith('t6_')},
      'payload_sections':payload,'hooks':hooks,'import_changes':imports,'extent_edit':extent_edit,
      'eboot_changes':changes,'controller_record_address':'08C7ED00','controller_record_bytes':688,
      'controller_event_count':16,'controller_event_bytes':32,'return_controller_installed':True,
      'live_private_room_handover_verified':False,'live_private_rematch_verified':False,
      'live_private_return_verified':False,'relay_verified':False,'uninvolved_lobby_client_verified':False,
      'independent_pairs_verified':False,'in_fight_abort_recovery_implemented':False,
      'loading_freeze_watchdog_implemented':False,'runtime_test_ports_linked':False,
      'compact_memory_layout':True,'load_end':'08C7F128','same_loaded_extent_as_lifecycle_test02':True,
      'empty_group_transition_deferred':True,'initial_setting_exit_keeps_initial_cleanup_path':True,
      'confirmed_cleanup_allows_fresh_acceptance':True,'failed_session_tokens_retired_on_rebind':True,
      'native_drain_budget_separate_from_socket_backpressure':True,'controller_record_version':3,
      'full_native_adhocctl_termination_supported':True,'disconnect_callback_waits_for_native_terminal_proof':True,
      'unsent_identical_tail_control_retries_coalesced':True,
      'native_lobby_consumers_continue_until_actual_group_move':True,
      'rematch_preparing_hold_keeps_native_message_consumers':True,
      'accepted_initial_session_retires_native_tx_through_cancelled_state':True,
      'accepted_initial_session_discards_bounded_old_native_socket_traffic':True,
      'native_adhoc_termination_closes_control_before_socket_ids_reused':True,
      'successful_native_error_shutdown_retires_exited_private_session':True,
      'limitations':['In-fight native abort and loading-freeze recovery route is not mapped',
                     'A crashed guest cannot run ISO cleanup; the surviving peer has protocol timeouts',
                     'Failed cleanup keeps a guard and can require a fresh boot',
                     'Packet relays must allow the extra control port19374',
                     'Stock PPSSPP live room migration and original packet sender still require testing']}

if __name__=='__main__':
    checked=json.loads((HERE/'private-lobby-build-test-report.json').read_text())
    _,manifest=make_private_eboot()
    assert checked['passed']and checked['candidate_eboot_sha256']==manifest['candidate_eboot_sha256']
    build(SOURCE,DESTINATION,'private-lobby',make_private_eboot)
