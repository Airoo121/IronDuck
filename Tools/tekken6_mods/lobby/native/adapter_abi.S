.set noreorder
.set noat
.option pic0
.text
#include "volatile_save.inc"
/* Every patched game caller is PSP EABI32. The new C has an O32 home
 * area of its own; no O32 callee may overwrite the game's caller frame. */
.macro adapter_bridge native_name, c_name
    .globl \native_name
    .type \native_name,@function
\native_name:
    addiu $sp,$sp,-32
    sw $ra,28($sp)
    jal \c_name
    nop
    lw $ra,28($sp)
    jr $ra
    addiu $sp,$sp,32
    .size \native_name,.-\native_name
.endm
adapter_bridge t6_adapter_root_update_eabi,t6_adapter_root_update
adapter_bridge t6_adapter_root_destructor_a_eabi,t6_adapter_root_destructor_a
adapter_bridge t6_adapter_root_destructor_b_eabi,t6_adapter_root_destructor_b
adapter_bridge t6_adapter_setting_entry_eabi,t6_adapter_setting_entry
adapter_bridge t6_adapter_setting_exit_eabi,t6_adapter_setting_exit
adapter_bridge t6_adapter_setting_update_eabi,t6_setting_update
adapter_bridge t6_adapter_setting_draw_eabi,t6_setting_draw
adapter_bridge t6_adapter_rematch_update_eabi,t6_adapter_rematch_update
adapter_bridge t6_adapter_alive_eabi,t6_adapter_alive
adapter_bridge t6_adapter_matching_eabi,t6_adapter_matching
adapter_bridge t6_adapter_service_eabi,t6_adapter_service
adapter_bridge t6_adapter_frame_eabi,t6_adapter_frame
adapter_bridge t6_adapter_adhoc_term_eabi,t6_adapter_adhoc_term
adapter_bridge t6_eabi_native_create,t6_native_create_o32

/* Original call089BE2AC invokes the four-instruction reference increment.
 * Keep its original delay-slot pool store in the game. Bind freshness AFTER
 * that call and BEFORE worker activation/first message births. Restore its
 * return and all volatile/HI/LO state across the added observer. */
.globl t6_adapter_pool_hook
.type t6_adapter_pool_hook,@function
t6_adapter_pool_hook:
    addiu $sp,$sp,-32
    sw $ra,28($sp)
    jal 0x089B6E5C
    nop
    save_volatile
    move $a0,$s7
    jal t6_adapter_pool_created
    move $a1,$s6
    restore_volatile
    lw $ra,28($sp)
    jr $ra
    addiu $sp,$sp,32
.size t6_adapter_pool_hook,.-t6_adapter_pool_hook
