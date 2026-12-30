.set noreorder
.set noat
.option pic0
.text
/* Original callers use EABI32. Give each new O32 observer its own argument
 * home area and preserve the exact original return value. No extra args.
 */
.macro lifecycle_bridge native_name, c_name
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
lifecycle_bridge t6_lifecycle_root_update_eabi,t6_lifecycle_root_update_o32
lifecycle_bridge t6_lifecycle_root_destructor_a_eabi,t6_lifecycle_root_destructor_a_o32
lifecycle_bridge t6_lifecycle_root_destructor_b_eabi,t6_lifecycle_root_destructor_b_o32
lifecycle_bridge t6_lifecycle_rematch_update_eabi,t6_lifecycle_rematch_update_o32
lifecycle_bridge t6_lifecycle_frame_eabi,t6_lifecycle_frame_o32
