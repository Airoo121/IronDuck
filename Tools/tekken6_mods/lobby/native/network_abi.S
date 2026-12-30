/* The original PSP game/imports use EABI32: args5..7 are t0,t1,t2.
 * New freestanding C uses O32: args5..7 are stack+16,+20,+24.
 * These bridges are not installed in the source ISO by this file.
 */
.set noreorder
.set noat
.option pic0
.text
.globl t6_eabi_native_send
.type t6_eabi_native_send,@function
t6_eabi_native_send:
    addiu $sp,$sp,-32
    sw $ra,28($sp)
    sw $t0,16($sp)
    sw $t1,20($sp)
    sw $t2,24($sp)
    jal t6_native_send_o32
    nop
    lw $ra,28($sp)
    addiu $sp,$sp,32
    jr $ra
    nop
.size t6_eabi_native_send,.-t6_eabi_native_send
.globl t6_eabi_native_recv
.type t6_eabi_native_recv,@function
t6_eabi_native_recv:
    addiu $sp,$sp,-32
    sw $ra,28($sp)
    sw $t0,16($sp)
    sw $t1,20($sp)
    sw $t2,24($sp)
    jal t6_native_recv_o32
    nop
    lw $ra,28($sp)
    addiu $sp,$sp,32
    jr $ra
    nop
.size t6_eabi_native_recv,.-t6_eabi_native_recv
.globl t6_psp_pdp_send
.type t6_psp_pdp_send,@function
t6_psp_pdp_send:
    lw $t0,16($sp)
    lw $t1,20($sp)
    lw $t2,24($sp)
    j 0x08B89158
    nop
.size t6_psp_pdp_send,.-t6_psp_pdp_send
.globl t6_psp_pdp_recv
.type t6_psp_pdp_recv,@function
t6_psp_pdp_recv:
    lw $t0,16($sp)
    lw $t1,20($sp)
    lw $t2,24($sp)
    j 0x08B89160
    nop
.size t6_psp_pdp_recv,.-t6_psp_pdp_recv
.globl t6_psp_pdp_create
.type t6_psp_pdp_create,@function
t6_psp_pdp_create:
    j 0x08B89140
    nop
.size t6_psp_pdp_create,.-t6_psp_pdp_create
.globl t6_psp_pdp_delete
.type t6_psp_pdp_delete,@function
t6_psp_pdp_delete:
    j 0x08B89148
    nop
.size t6_psp_pdp_delete,.-t6_psp_pdp_delete
