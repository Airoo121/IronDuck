/* Quick Match entry points. Each one runs the game instructions its jump replaced. */
	.set noreorder
	.set hardfloat
	.text
	.globl qm_call1
	.globl qm_call2
	.globl qm_call3
	.globl qm_call
qm_call1:                /* see quick_match.h ; the unused arguments are 0 */
	move $a2,$zero
qm_call2:
	move $a3,$zero
qm_call3:
	move $t3,$zero
	move $t0,$zero
	move $t1,$zero
	b 1f
	move $t2,$zero
qm_call:                 /* qm_call(at, a..g) */
	lw $t3,16($sp)
	lw $t0,20($sp)
	lw $t1,24($sp)
	lw $t2,28($sp)
1:	move $t9,$a0
	move $a0,$a1
	move $a1,$a2
	move $a2,$a3
	move $a3,$t3
	move $t8,$sp
	addiu $sp,$sp,-32
	li $v0,-16
	and $sp,$sp,$v0
	sw $t8,16($sp)
	sw $ra,20($sp)   /* not in the delay slot: jalr has already changed $ra there */
	jalr $t9
	nop
	lw $ra,20($sp)
	jr $ra
	lw $sp,16($sp)
	.globl qm_text_hook
qm_text_hook:            /* 08970398: beqz v0,089704A0 / andi a1,a1,0xFFFF. Modded ISOs have their own
                          * hook two instructions earlier and come back here. */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	sw $a0,24($sp)
	sw $a1,20($sp)
	sw $a2,16($sp)
	sw $v0,12($sp)
	jal qm_text
	move $a0,$a1
	lw $ra,28($sp)
	lw $a0,24($sp)
	lw $a1,20($sp)
	lw $a2,16($sp)
	lw $t0,12($sp)
	bnez $v0,1f
	addiu $sp,$sp,32
	bnez $t0,2f
	andi $a1,$a1,0xFFFF
	j 0x089704A0
	nop
2:	j 0x089703A0
	nop
1:	jr $ra
	nop
	.globl qm_menu_hook
qm_menu_hook:            /* 08A086EC: addiu sp,sp,-16 / sw s0,0(sp) */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	jal qm_menu
	sw $a0,24($sp)
	lw $ra,28($sp)
	lw $a0,24($sp)
	addiu $sp,$sp,16
	j 0x08A086F4
	sw $s0,0($sp)
	.globl qm_pick_hook
qm_pick_hook:            /* 08A0F3F4: move v1,v0 / addiu v0,zero,2 */
	move $a0,$v0
	addiu $sp,$sp,-16
	jal qm_pick
	move $a1,$s3
	addiu $sp,$sp,16
	move $v1,$v0
	j 0x08A0F3FC
	addiu $v0,$zero,2
	.globl qm_row_hook
qm_row_hook:             /* the row's entry in the menu's action switch: as BATTLE LOBBY, to our screens */
	b 1f
	move $v1,$zero
	.globl qm_lobby_row_hook
qm_lobby_row_hook:
	li $v1,1
1:	lui $v0,%hi(qm_mail+232)
	sw $v1,%lo(qm_mail+232)($v0)   /* lobby */
	jal 0x08A08674
	li $a0,1009
	j 0x089EA298
	nop
	.globl qm_submode_hook
qm_submode_hook:         /* 08A073B4: lw a2,0(v0) / sltiu v1,a2,1000 ; s0 = online root */
	lw $a2,0($v0)
	li $v1,1009
	beq $a2,$v1,1f
	nop
	j 0x08A073BC
	sltiu $v1,$a2,1000
1:	jal qm_create
	move $a0,$s0
	j 0x08A07418
	nop
	.globl qm_view_hook
qm_view_hook:            /* instead of 08826230: copies the camera's matrix to the one for places on the screen (08BFC7A0) */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	sw $s0,24($sp)
	move $s0,$a0
	jal 0x08826230
	nop
	jal qm_turn_frame
	addiu $a0,$s0,-0xE0
	beqz $v0,2f
	nop
	jal qm_turn_middle
	addiu $a0,$s0,-0xE0
	/* Half a turn of the scene round the upright axis through the middle of the fighters,
	 * p -> sum - p in x and z: the x and z columns change sign, the last one gets the sum. */
	lui $t0,%hi(0x08BFC7A0)
	addiu $t0,$t0,%lo(0x08BFC7A0)
	lui $t1,%hi(qm_turn_sum)
	addiu $t1,$t1,%lo(qm_turn_sum)
	lwc1 $f0,0($t1)
	lwc1 $f1,4($t1)
	li $t1,4
1:	lwc1 $f2,0($t0)
	lwc1 $f3,0x20($t0)
	lwc1 $f4,0x30($t0)
	mul.s $f5,$f0,$f2
	add.s $f4,$f4,$f5
	mul.s $f5,$f1,$f3
	add.s $f4,$f4,$f5
	neg.s $f2,$f2
	neg.s $f3,$f3
	swc1 $f2,0($t0)
	swc1 $f3,0x20($t0)
	swc1 $f4,0x30($t0)
	addiu $t1,$t1,-1
	bnez $t1,1b
	addiu $t0,$t0,4
2:	lw $ra,28($sp)
	lw $s0,24($sp)
	jr $ra
	addiu $sp,$sp,32
	.globl qm_look_hook
qm_look_hook:            /* instead of 08ACAB14 at 08955500: aims the picture. $a0 eye, $a1 target, $a2 up are
                          * copies on the stack, $s1 is the camera + 0x60. The same half turn as above. */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	sw $a0,16($sp)
	sw $a1,20($sp)
	sw $a2,24($sp)
	jal qm_turn_picture
	addiu $a0,$s1,-0x60
	beqz $v0,1f
	nop
	jal qm_turn_middle
	addiu $a0,$s1,-0x60
	lw $a0,16($sp)
	lw $a1,20($sp)
	lw $a2,24($sp)
	lui $t0,%hi(qm_turn_sum)
	addiu $t0,$t0,%lo(qm_turn_sum)
	lwc1 $f2,0($t0)
	lwc1 $f3,4($t0)
	lwc1 $f0,0($a0)      /* the eye */
	lwc1 $f1,8($a0)
	sub.s $f0,$f2,$f0
	sub.s $f1,$f3,$f1
	swc1 $f0,0($a0)
	swc1 $f1,8($a0)
	lwc1 $f0,0($a1)      /* where it looks */
	lwc1 $f1,8($a1)
	sub.s $f0,$f2,$f0
	sub.s $f1,$f3,$f1
	swc1 $f0,0($a1)
	swc1 $f1,8($a1)
	lwc1 $f0,0($a2)
	lwc1 $f1,8($a2)
	neg.s $f0,$f0
	neg.s $f1,$f1
	swc1 $f0,0($a2)
	swc1 $f1,8($a2)
1:	lw $a0,16($sp)
	lw $a1,20($sp)
	lw $a2,24($sp)
	lw $ra,28($sp)
	j 0x08ACAB14
	addiu $sp,$sp,32

	.globl qm_place
qm_place:                /* qm_place(movie, part, cursor): as 0893DB64, the cursor 8, 15 from the face's corner */
	move $t8,$sp
	addiu $sp,$sp,-48
	li $v0,-16
	and $sp,$sp,$v0
	sw $t8,16($sp)
	sw $ra,20($sp)
	sw $a0,24($sp)
	sw $a2,28($sp)
	move $a2,$sp
	jal 0x08B12DBC
	addiu $a3,$sp,4
	lwc1 $f12,0($sp)
	lwc1 $f13,4($sp)
	li $t0,0x41000000
	mtc1 $t0,$f0
	li $t0,0x41700000
	mtc1 $t0,$f1
	add.s $f12,$f12,$f0
	add.s $f13,$f13,$f1
	lw $a0,24($sp)
	jal 0x08B12A7C
	lw $a1,28($sp)
	lw $ra,20($sp)
	jr $ra
	lw $sp,16($sp)

	.globl qm_mirror
qm_mirror:
	lwc1 $f0,0($a1)
	lwc1 $f1,0($a0)
	sub.s $f0,$f0,$f1
	jr $ra
	swc1 $f0,0($a0)
	.globl qm_twice
qm_twice:
	lwc1 $f0,0($a1)
	lwc1 $f1,0($a2)
	add.s $f0,$f0,$f1
	add.s $f0,$f0,$f0
	jr $ra
	swc1 $f0,0($a0)
	.globl qm_aim
qm_aim:                  /* $a0 result, $a1 eye (+0x10: where it looks), $a2 and $a3 the bodies */
	lwc1 $f0,0x10($a1)
	lwc1 $f4,0($a1)
	sub.s $f0,$f0,$f4    /* into the picture, x */
	lwc1 $f1,0x18($a1)
	lwc1 $f4,8($a1)
	sub.s $f1,$f1,$f4    /* and z */
	lwc1 $f2,0($a2)
	lwc1 $f4,0($a3)
	sub.s $f2,$f2,$f4    /* from one body to the other, x */
	lwc1 $f3,8($a2)
	lwc1 $f4,8($a3)
	sub.s $f3,$f3,$f4    /* and z */
	mul.s $f4,$f3,$f0
	mul.s $f5,$f2,$f1
	sub.s $f4,$f4,$f5    /* to the side * distance */
	mul.s $f5,$f2,$f0
	mul.s $f6,$f3,$f1
	add.s $f5,$f5,$f6    /* into the picture * distance */
	mul.s $f6,$f0,$f0
	mul.s $f7,$f1,$f1
	add.s $f6,$f6,$f7    /* distance^2 */
	li $t0,0x3F800000    /* 1 */
	mtc1 $t0,$f7
	c.lt.s $f6,$f7
	nop
	bc1t 1f
	nop
	mul.s $f4,$f4,$f5
	mul.s $f6,$f6,$f6
	div.s $f4,$f4,$f6
	li $t0,0x3E800000    /* 1/4 */
	mtc1 $t0,$f7
	mul.s $f4,$f4,$f7
	mul.s $f0,$f0,$f4
	mul.s $f1,$f1,$f4
	neg.s $f1,$f1
	swc1 $f1,0($a0)
	swc1 $f0,4($a0)
1:	jr $ra
	nop
	.globl qm_select_hook
qm_select_hook:          /* the pictures of the character select: lw s2,0x6C or 0x84(a0) = the player for side $s4 */
	addiu $sp,$sp,-16
	sw $ra,12($sp)
	jal qm_display_turned
	sw $a0,8($sp)
	lw $a0,8($sp)
	lw $ra,12($sp)
	xor $v0,$v0,$s4
	bnez $v0,1f
	addiu $sp,$sp,16
	jr $ra
	lw $s2,0x6C($a0)
1:	jr $ra
	lw $s2,0x84($a0)

	.globl qm_percent_hook
qm_percent_hook:         /* the life in percent at time up: $a1 is the fighter for the left number, $a0 for the right */
	addiu $sp,$sp,-16
	sw $ra,12($sp)
	jal qm_display_turned
	nop
	lui $v1,0x08C1
	bnez $v0,1f
	lw $ra,12($sp)
	lw $a1,-0x5080($v1)
	b 2f
	lw $a0,-0x507C($v1)
1:	lw $a0,-0x5080($v1)
	lw $a1,-0x507C($v1)
2:	jr $ra
	addiu $sp,$sp,16

	.globl qm_lamps_hook
qm_lamps_hook:           /* the round lamps: $s1 is the first place of player 1's, $s2 of player 2's */
	addiu $sp,$sp,-16
	sw $ra,12($sp)
	jal qm_display_turned
	nop
	li $s1,0x3F
	addu $s1,$s1,$v0
	li $s2,0x40
	subu $s2,$s2,$v0
	lw $ra,12($sp)
	jr $ra
	addiu $sp,$sp,16

	.globl qm_label_hook
qm_label_hook:           /* 08A35B94: addiu sp,sp,-32 / sw s0,0(sp) ; a0 = label */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	sw $a0,24($sp)
	jal qm_label
	sw $a1,20($sp)
	lw $ra,28($sp)
	lw $a0,24($sp)
	bnez $v0,1f
	lw $a1,20($sp)
	j 0x08A35B9C     /* our 32 bytes of the stack are the ones it takes */
	sw $s0,0($sp)
1:	jr $ra
	addiu $sp,$sp,32

	.globl qm_message_hook
qm_message_hook:         /* 08A2DB7C: addiu sp,sp,-320 / sw s5,292(sp) ; *a0 = message, a1 = where the text goes */
	addiu $sp,$sp,-48
	sw $ra,44($sp)
	sw $a0,40($sp)
	sw $a1,36($sp)
	sw $a2,32($sp)
	sw $a3,28($sp)
	sw $t0,24($sp)
	sw $t1,20($sp)
	jal qm_message
	nop
	lw $ra,44($sp)
	lw $a0,40($sp)
	lw $a1,36($sp)
	lw $a2,32($sp)
	lw $a3,28($sp)
	lw $t0,24($sp)
	lw $t1,20($sp)
	bnez $v0,1f
	addiu $sp,$sp,48
	addiu $sp,$sp,-320
	j 0x08A2DB84
	sw $s5,292($sp)
1:	jr $ra
	nop
	.globl qm_part_hook
qm_part_hook:            /* 08969BB0: jal 0888D148, the file loader's request for a whole file. With a length in
                          * qm_part it becomes 0888CFCC, the game's own request for a part of one. */
	lui $t4,%hi(qm_part)
	addiu $t4,$t4,%lo(qm_part)
	lw $t5,4($t4)
	bnez $t5,1f
	nop
	j 0x0888D148
	nop
1:	lw $t6,0($sp)
	lw $t2,0($t4)    /* start */
	sw $t3,0($sp)
	sw $t6,4($sp)
	j 0x0888CFCC
	move $t3,$t5     /* length */

/* The camera follows the fighters by the side they are on (+0x268), and for the owner of a turned
 * screen qm_side has changed that for the buttons. The camera gets the real one: with the other
 * it turns the wrong way when the fighters move round each other. Changes only \out and $at. */
	.macro real_side out, fighter, field=0x268
	.set noat
	addiu $sp,$sp,-16
	sw $t8,0($sp)
	sw $t9,4($sp)
	lui $t9,%hi(qm_mail)
	addiu $t9,$t9,%lo(qm_mail)
	lw $t8,\field(\fighter)
	lw $at,28($t9)       /* role */
	sltiu $at,$at,3      /* ROLE_PLAYED or ROLE_WATCH */
	bnez $at,2f
	lbu $t9,57($t9)      /* turned_fighters */
	lui $at,0x08C0
	ori $at,$at,0x7860   /* player 1 */
	beq \fighter,$at,1f
	lui $at,0x08C1
	addiu $at,$at,-0x7E70  /* player 2, 08C08190 */
	bne \fighter,$at,2f
	srl $t9,$t9,1
1:	andi $t9,$t9,1
	xor $t8,$t8,$t9
2:	move \out,$t8
	lw $t8,0($sp)
	lw $t9,4($sp)
	addiu $sp,$sp,16
	.set at
	.endm
	.globl qm_side_fight
qm_side_fight:           /* 0894CE58: lw v0,0x268(v1) / bnez v0,0894CFFC / mtc1 zero,f0 */
	real_side $v0,$v1
	bnez $v0,1f
	mtc1 $zero,$f0
	j 0x0894CE64
	nop
1:	j 0x0894CFFC
	nop
	.globl qm_side_throw
qm_side_throw:           /* 0894DBAC: lw v0,0x268(s1) */
	real_side $v0,$s1
	jr $ra
	nop
	.globl qm_side_attack
qm_side_attack:          /* 0894E770: lw v1,0x268(a1) */
	real_side $v1,$a1
	jr $ra
	nop
	/* Throws and special moves bring a camera of their own, in two versions: at $v1, +6 for a fighter on
	 * the left, +8 for one on the right. With the changed side the picture went off the other way. */
	.globl qm_side_move
qm_side_move:            /* 088CD100: sw a0,0x1D4(s6) / beqz a1,088CD198 ; $a1 is +0x264 of the fighter $s6 */
	real_side $a1,$s6,0x264
	bnez $a1,1f
	sw $a0,0x1D4($s6)
	j 0x088CD194
	nop
1:	j 0x088CD108
	nop
	.globl qm_side_move_id
qm_side_move_id:         /* 088CD260: beql a1,zero,088CD190 / lh v0,6(v1) */
	real_side $a1,$s6,0x264
	bnez $a1,1f
	nop
	j 0x088CD190
	lh $v0,6($v1)
1:	j 0x088CD268
	nop
	.globl qm_side_close
qm_side_close:           /* 0894EACC: lw v1,0x268(s2) */
	real_side $v1,$s2
	jr $ra
	nop
	.globl qm_rematch_host_hook
qm_rematch_host_hook:    /* 08A15388: jal 08A369DC ; $s2 is the screen */
	j qm_rematch_host
	move $a1,$s2
	.globl qm_rematch_size_hook
qm_rematch_size_hook:    /* 08A366C0: li a2,0x55 / move a3,zero / jr t9 / addiu sp,sp,0x70 ; the height of REMATCH OPTIONS */
	lui $v0,%hi(qm_mail+232)
	lw $v0,%lo(qm_mail+232)($v0)
	beqz $v0,1f
	li $a2,0x55
	li $a2,0x65          /* a row more in a player lobby */
1:	jr $t9
	addiu $sp,$sp,0x70
	.globl qm_battle_start_hook
qm_battle_start_hook:    /* 08A2A748: lw v0,room / lw v1,0x118(v0) ; the room's address is in 08C1B8F4 */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	lui $a0,0x08C2
	jal qm_battle_start
	lw $a0,-0x470C($a0)
	move $v1,$v0
	lw $ra,28($sp)
	jr $ra
	addiu $sp,$sp,32
	.globl qm_progress_box
qm_progress_box:         /* instead of 08A3807C where the lobby opens "Connecting..." and the like */
	lui $v0,%hi(qm_ready)
	lw $v0,%lo(qm_ready)($v0)
	bnez $v0,1f
	lui $v0,%hi(qm_wait)
	lw $v0,%lo(qm_wait)($v0)
	bnez $v0,2f
	nop
	j 0x08A3807C
	nop
1:	jr $ra
	nop
2:	j qm_wait_box
	nop
	.globl qm_window_draw_hook
qm_window_draw_hook:     /* 0897F6F4: jalr v0, the drawing of one part of a window */
	lui $t8,%hi(qm_ready)
	lw $t8,%lo(qm_ready)($t8)
	bnez $t8,1f
	nop
	jr $v0
	nop
1:	jr $ra
	nop
	.macro only_without_wait  /* back to the caller while the "Please wait..." window is alone; uses $v1 */
	lui $v1,%hi(qm_wait)
	lw $v1,%lo(qm_wait)($v1)
	beqz $v1,9f
	nop
	jr $ra
	nop
9:
	.endm
	.globl qm_picture_draw_hook
qm_picture_draw_hook:    /* 089276B8: move v0,a0 / lw a0,0x64(a0) ; draws one moving picture (the map, "Get ready", VS) */
	only_without_wait
	lui $v1,%hi(qm_ready)
	lw $v1,%lo(qm_ready)($v1)
	beqz $v1,1f
	lhu $v0,0x70($a0)
	li $v1,0xE2          /* the frames of the lobby's player list */
	beq $v0,$v1,2f
1:	move $v0,$a0
	j 0x089276C0
	lw $a0,0x64($a0)
2:	jr $ra
	nop
	.globl qm_name_hook
qm_name_hook:            /* instead of 08993E50 in the display of the fight: a1 is the text of player 1's or player 2's
                            name (08BE53D0, 08BE53D4). A turned screen has them the other way round */
	addiu $sp,$sp,-32
	sw $ra,28($sp)
	sw $a0,24($sp)
	sw $a1,20($sp)
	sw $a2,16($sp)
	sw $a3,12($sp)
	jal qm_display_turned
	sw $t0,8($sp)
	lw $ra,28($sp)
	lw $a0,24($sp)
	lw $a1,20($sp)
	lw $a2,16($sp)
	lw $a3,12($sp)
	lw $t0,8($sp)
	beqz $v0,1f
	lui $t1,0x08BE
	lw $t2,0x53D0($t1)
	lw $t3,0x53D4($t1)
	addu $t2,$t2,$t3
	subu $a1,$t2,$a1
1:	j 0x08993E50
	addiu $sp,$sp,32

	.globl qm_names_draw_hook
qm_names_draw_hook:      /* 0892EE54: addiu sp,sp,-16 / sw s1,4(sp) ; draws both players' names and ranks */
	only_without_wait
	addiu $sp,$sp,-16
	sw $ra,12($sp)
	jal qm_fight_texts
	sw $a0,8($sp)
	lw $a0,8($sp)
	lw $ra,12($sp)
	j 0x0892EE5C
	sw $s1,4($sp)
	.globl qm_window_close_hook
qm_window_close_hook:    /* 08984B9C: andi a1,a1,255 / sll v0,a1,2 ; closes a message window */
	lui $v1,%hi(qm_wait)
	lw $v1,%lo(qm_wait)($v1)
	li $v0,2             /* WAIT_LOADING: ours stays ... */
	bne $v0,$v1,1f
	li $v0,0x08A2C2CC    /* ... unless the connection was lost (08A2C0A0): the game waits for */
	bne $v0,$ra,2f       /* the end of this window before it tells the player */
	lui $v1,%hi(qm_wait)
	sw $zero,%lo(qm_wait)($v1)
1:	andi $a1,$a1,0xFF
	j 0x08984BA4
	sll $v0,$a1,2
	.globl qm_print_hook
qm_print_hook:           /* 08896904: jal 0896E060, "is there a font?", before a text is printed ; 0: print nothing */
	lui $v0,%hi(qm_wait)
	lw $v0,%lo(qm_wait)($v0)
	beqz $v0,1f
	lhu $v1,22($sp)      /* whose text? */
	addiu $v1,$v1,-0x0897
	sltiu $v1,$v1,2      /* 0897xxxx and 0898xxxx are the message windows */
	beqz $v1,2f
	nop
	j 0x0896E060
	nop
1:	lui $v0,%hi(qm_ready)
	lw $v0,%lo(qm_ready)($v0)
	beqz $v0,3f
	li $v0,0x08A0        /* the lobby's own: the seconds left for the battle settings */
	beq $v0,$v1,2f
	nop
3:	j 0x0896E060
	nop
2:	jr $ra
	move $v0,$zero
	.globl qm_result_hook
qm_result_hook:          /* 089196B4: lw v1,0x64(s1) / beq v1,a1,089196D0 / move a0,zero ; "YOU WIN" or "YOU LOSE"? 0x4C of
                          * $s0 is the winner. A spectator has not won or lost: qm_fight_texts tells who has. */
	lui $t8,%hi(qm_mail)
	lw $t8,%lo(qm_mail)+28($t8)
	li $t9,4             /* ROLE_WATCH */
	beq $t8,$t9,1f
	lw $v1,0x64($s1)
	bne $v1,$a1,2f
	move $a0,$zero
	j 0x089196D0
	nop
2:	j 0x089196C0
	nop
1:	lw $v1,0x4C($s0)
	addiu $v1,$v1,1
	lui $t8,%hi(qm_winner)
	j 0x08919648
	sw $v1,%lo(qm_winner)($t8)
	.globl qm_opponent_hook
qm_opponent_hook:        /* 08A2C290: lw a0,0x150(v0) / li v1,10 ; every frame: is the opponent still there? $s0 is the battle mode. $v0 and $v1 are free behind it */
	addiu $sp,$sp,-16
	sw $ra,12($sp)
	lw $a0,0x150($v0)
	jal qm_watching
	sw $a0,8($sp)
	lw $a0,8($sp)
	lw $ra,12($sp)
	addiu $sp,$sp,16
	beqz $v0,1f
	li $v1,10
	move $a0,$zero       /* 2: the spectator goes. In the own room the game sees nothing wrong */
	addiu $v0,$v0,-1
	bnez $v0,1f
	nop
	move $a0,$v1
	sw $zero,0x390($s0)
	/* With rollback the first frame of a round after the first waits until its buttons are used
	 * (GateSimulationUpdate): the same here, or every timer of the round runs one frame early.
	 * On at 08A2C26C, behind the frame: the caller of 088DD1A0 itself must stay as the rollback knows it. */
	lui $t8,0x08C1
	lw $t8,0x40B4($t8)   /* 08C140B4: a round after the first starts */
	lw $t9,0x3A8($s0)    /* no error */
	bne $t8,$v1,1f
	lui $t8,0x08C2
	bnez $t9,1f
	lw $t8,-0x6334($t8)  /* 08C19CCC: the buttons */
	beqz $t8,1f
	lw $t9,0x17C($s0)    /* a fight is there */
	beqz $t9,1f
	lw $t8,96($t8)       /* the first ones not used yet */
	bnez $t8,1f
	nop
	j 0x08A2C26C
	sw $zero,0x120($s0)
1:	jr $ra
	nop
