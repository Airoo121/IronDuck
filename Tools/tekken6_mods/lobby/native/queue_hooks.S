/* Trampolines for exact TEST37 queue sites. Not installed by the build script.
 * Preserve the EABI caller's volatile registers and HI/LO across O32 C calls.
 * Saves start after O32's 16-byte argument home area.
 */
.set noreorder
.set noat
.option pic0
.text
#include "volatile_save.inc"

.globl t6_native_birth_hook
.type t6_native_birth_hook,@function
t6_native_birth_hook:
    save_volatile
    jal t6_queue_enabled
    nop
    beq $v0,$zero,1f
    nop
    jal t6_queue_record
    lw $a0,24($sp)
1:
    restore_volatile
    sw $a0,8($v1)
    lw $v0,36($a1)
    j 0x089C0740
    nop
.size t6_native_birth_hook,.-t6_native_birth_hook

.globl t6_native_message_hook
.type t6_native_message_hook,@function
t6_native_message_hook:
    save_volatile
    jal t6_queue_filter_enabled
    nop
    beq $v0,$zero,2f
    nop
    jal t6_queue_admit
    move $a0,$s1
    beq $v0,$zero,3f
    nop
2:
    restore_volatile
    addiu $a0,$zero,1
    lw $v0,8($s1)
    j 0x089C0114
    nop
3:
    restore_volatile
    j 0x089C0124
    nop
.size t6_native_message_hook,.-t6_native_message_hook

.globl t6_native_packet_begin_hook
.type t6_native_packet_begin_hook,@function
t6_native_packet_begin_hook:
    save_volatile
    jal t6_queue_prepare_packet
    lw $a0,28($sp)
    restore_volatile
    j 0x089C0400
    nop
.size t6_native_packet_begin_hook,.-t6_native_packet_begin_hook
