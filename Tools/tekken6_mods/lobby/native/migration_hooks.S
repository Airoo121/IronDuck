.set noreorder
.set noat
.option pic0
.text
#include "volatile_save.inc"

/* Existing consumers still remove/destruct each event. Only their error
 * classification is suppressed while a controller-owned group move runs.
 * WAIT has no intentional disconnect and must not suppress real errors.
 */
.globl t6_parent_health_hook
.type t6_parent_health_hook,@function
t6_parent_health_hook:
    save_volatile
    jal t6_gate_suppress_errors
    nop
    beq $v0,$zero,1f
    nop
    restore_volatile
    move $v1,$zero
    move $a0,$sp
    j 0x08A07A38
    nop
1:
    restore_volatile
    lbu $v1,6($sp)
    move $a0,$sp
    j 0x08A07A38
    nop
.size t6_parent_health_hook,.-t6_parent_health_hook

.globl t6_root_health_hook
.type t6_root_health_hook,@function
t6_root_health_hook:
    save_volatile
    jal t6_gate_suppress_errors
    nop
    beq $v0,$zero,2f
    nop
    restore_volatile
    addiu $v0,$zero,1
    j 0x08A074B0
    nop
2:
    restore_volatile
    lbu $v0,6($sp)
    slti $v0,$v0,7
    j 0x08A074B0
    nop
.size t6_root_health_hook,.-t6_root_health_hook
