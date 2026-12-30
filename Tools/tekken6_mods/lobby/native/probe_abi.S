.set noreorder
.set noat
.option pic0
.text
/* Original EABI callers provide no O32 home area. Reserve our own before
 * entering the C observer so its spills cannot overwrite native caller data.
 * These four original callbacks use only a0; results are preserved in v0.
 */
.macro observer_bridge native_name, c_name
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
observer_bridge t6_probe_root_update_eabi,t6_probe_root_update_o32
observer_bridge t6_probe_setting_entry_eabi,t6_probe_setting_entry_o32
observer_bridge t6_probe_root_destructor_a_eabi,t6_probe_root_destructor_a_o32
observer_bridge t6_probe_root_destructor_b_eabi,t6_probe_root_destructor_b_o32
