	org CURRENT_BANK
	rorg $f000

BANK_0

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@ These routines put at beginning of each bank so all have access @@@@@@@@@@@@@@@@@@@@@
blank_scanlines
	sta WSYNC
	dex
	bne blank_scanlines			;can use .blank_scanlines in any bank
	rts

blank_scanlines_aud				;can use .blank_scanlines_aud in any bank
	sta WSYNC
	lda #AMPLITUDE
	sta AUDV0
	dex
	bne blank_scanlines_aud
	rts
;@@@@@@@@@@@@@@@@@@@@@ These routines put at beginning of each bank so all have access @@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@ Code block that gets copied into RAM for bank routine dispatch @@@@@@@@@@@@@@@@@
jump_code
	cmp BANK0
	jsr jump_code
	cmp BANK0
	rts
;@@@@@@@@@@@@@@@@@ Code block that gets copied into RAM for bank routine dispatch @@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Cart Reset @@@@@@@@@@@@@@@@@@@@@@@@@@@@
start
	sei
	cld
clear_stack
	ldx #$0a				; ASL opcode = $0A
	inx
	txs
	pha
	bne clear_stack+1 

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@ Software Init @@@@@@@@@@@@@@@@@@@@@@@@@@@

	jsr read_save_key		;<SaveKey> sets sk_detect with presence of SaveKey

	ldx #9				;@ <FRAMEWORK>
loop_init_jump_code			;@
	lda jump_code,x		;@ Code needed for bank routine
	sta jump_code_RAM,x		;@ dispatch handler
	dex				;@
	bpl loop_init_jump_code	;@
	inx				;@
	stx DSPTR			;@
	stx DSPTR			;@
	stx DSWRITE			;@
	stx SETMODE			;@ FastFetch ON
	dex				;@
	stx CALLFN			;@ Init ARM call

	lda #DS31DATA			;@
	sta kernel			;@ read initial states
	lda #DS31DATA			;@ from ARM
	sta sound_mode			;@
	sta sound_save			;@
	tax				;@
	lda sound_mode_table,x		;@
	sta SETMODE			;@ set proper sound mode
	lda call_fn_table,x		;@
	sta call_fn			;@ apply proper function caller

	ldy _DETECT_FRAME_COUNT		;@
loop_init_frames			;@
	lda #%1110			;@
vertsync_init				;@
	sta WSYNC			;@ 10 dedicated 262 scanline frames to
	sta VSYNC			;@ time and detect TV type
	lsr 				;@
	bne vertsync_init		;@
	lda #$ff			;@
	sta CALLFN			;@
	ldx #129			;@
loop_frame_delay_init			;@
	sta WSYNC			;@
	sta WSYNC			;@
	dex				;@
	bne loop_frame_delay_init	;@
	dey				;@
	bpl loop_init_frames		;@
					;@
	lda #DS31DATA			;@
	sta tv_type			;@


	lda #80				;only for demonstration of positioning method purposes
	sta test_position		;

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Game Loop @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
main_game_loop

	lda sound_mode			; compare this frame's sound mode
	cmp sound_save			; to last frame's
	beq skip_change_modes		;
	sta sound_save			; apply new mode if change
	tax				; is detected
	lda sound_mode_table,x		;
	sta SETMODE			;
	lda call_fn_table,x		;
	sta call_fn			;
skip_change_modes			;
	tax				; branch to proper frame handler
	bne main_game_loop_sampled	; standard TIA or sampled sound

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Game Loop - Standard Sounds @@@@@@@@@@@@@@@@@@@@@@@@@@@@@
main_game_loop_standard

;@@@@@@@@@@@@@@@@@@@@
	lda #%1110
vertsync_std
	sta WSYNC
	sta VSYNC
	lsr 
	bne vertsync_std
	
	ldx tv_type
	lda upper_vblank_table,x
	sta TIM64T
;@@@@@@@@@@@@@@@@@@@@

	jsr upper_vblank_ARM

;@@@@@@@@@@@@@@@@@@@@
wait_vblank_end_std
	sta WSYNC
	lda INTIM
	bne wait_vblank_end_std
	sta VBLANK
;@@@@@@@@@@@@@@@@@@@@

	ldx kernel
	jsr call_bank_routine

;@@@@@@@@@@@@@@@@@@@@
	lda #2
	sta WSYNC
	sta VBLANK
	ldx tv_type
	lda lower_vblank_table,x
	sta TIM64T
;@@@@@@@@@@@@@@@@@@@@

	jsr lower_vblank_ARM

	lda audc0
	sta AUDC0
	lda audf0
	sta AUDF0
	lda audv0
	sta AUDV0
	lda audc1
	sta AUDC1
	lda audf1
	sta AUDF1
	lda audv1
	sta AUDV1

;@@@@@@@@@@@@@@@@@@@@
wait_overscan_std
	sta WSYNC
	lda INTIM	
	bne wait_overscan_std
;@@@@@@@@@@@@@@@@@@@@

	jmp main_game_loop
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Game Loop - Standard Sounds @@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Game Loop - Sampled Sounds @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
main_game_loop_sampled

;@@@@@@@@@@@@@@@@@@@@
	ldx #2
	ldy #3
vertsync_samp
	stx WSYNC
	stx VSYNC
	lda #AMPLITUDE
	sta AUDV0
	dey
	bne vertsync_samp
	sty WSYNC
	sty VSYNC
	lda #AMPLITUDE
	sta AUDV0
	
	ldx tv_type
	lda upper_vblank_table,x
	sta TIM64T
;@@@@@@@@@@@@@@@@@@@@

	jsr upper_vblank_ARM

;@@@@@@@@@@@@@@@@@@@@
wait_vblank_end_samp
	sta WSYNC
	lda #AMPLITUDE
	sta AUDV0
	lda INTIM
	bne wait_vblank_end_samp
	sta VBLANK
;@@@@@@@@@@@@@@@@@@@@

	ldx kernel
	jsr call_bank_routine

;@@@@@@@@@@@@@@@@@@@@
	ldx #2
	stx WSYNC
	stx VBLANK
	lda #AMPLITUDE
	sta AUDV0
	ldx tv_type
	lda lower_vblank_table,x
	sta TIM64T
;@@@@@@@@@@@@@@@@@@@@

	jsr lower_vblank_ARM

	lda audc1
	sta AUDC1
	lda audf1
	sta AUDF1
	lda audv1
	sta AUDV1

;@@@@@@@@@@@@@@@@@@@@
wait_overscan_samp
	sta WSYNC
	lda #AMPLITUDE
	sta AUDV0
	lda INTIM	
	bne wait_overscan_samp
;@@@@@@@@@@@@@@@@@@@@

	jmp main_game_loop
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Game Loop - Sampled Sounds @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@ Tables for Frame Dispatch @@@@@@@@@@@@

sound_mode_table		;for auto-adjust to SETMODE mirror
	.byte #$00
	.byte #$f0
	.byte #$00

call_fn_table			;for auto-adjust to call_fn mirror
	.byte #$ff
	.byte #$fe
	.byte #$fe

;@@@@@@@@@@@@ Tables for Frame Dispatch @@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@



;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@ Tables for VBlank Areas @@@@@@@@@@@@@

upper_vblank_table
	.byte UPPER_BLANK_TIMER_60
	.byte UPPER_BLANK_TIMER_50
lower_vblank_table
	.byte LOWER_BLANK_TIMER_60
	.byte LOWER_BLANK_TIMER_50

;@@@@@@@@@@@@@ Tables for VBlank Areas @@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@



;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@ Handle Upper VBlank ARM Call @@@@@@@@@@@@@@@@@@@@@@@@
upper_vblank_ARM


	ldx #<_C_routine
	stx DSPTR
	stx DSPTR
	ldx #_ARM_UPPER_VBLANK		;let ARM know we are lower VBlank
	stx DSWRITE

	ldx call_fn
	stx CALLFN

	ldx kernel			;after ARM upper VBlank dispatch kernel's prep routine
	lda kernel_prep_table_h,x
	pha
	lda kernel_prep_table_l,x
	pha
	rts
;@@@@@@@@@@@@@@@@@@@@

kernel_prep_table_h
	.byte #>(k_prep_00-1)
	.byte #>(k_prep_01-1)

kernel_prep_table_l
	.byte #<(k_prep_00-1)
	.byte #<(k_prep_01-1)

;@@@@@@@@@@@@@@@@@@@@@@@@ Handle Upper VBlank ARM Call @@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@



;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@ Handle Lower VBlank ARM Call @@@@@@@@@@@@@@@@@@@@@@@@
lower_vblank_ARM

	ldx #<_C_routine
	stx COLUBK			;clear color registers while X = 0
	stx COLUP0
	stx COLUP1
	stx COLUPF
	stx DSPTR
	stx DSPTR
	ldx #_ARM_LOWER_VBLANK		;let ARM know we are lower VBlank
	stx DSWRITE
	ldx SWCHA
	stx DSWRITE
	ldx SWCHB
	stx DSWRITE
	ldx INPT4
	stx DSWRITE
	ldx INPT5
	stx DSWRITE			;all Atari inputs to ARM
	ldx sk_detect			;<SaveKey>
	stx DSWRITE			;<SaveKey>

	ldx call_fn
	stx CALLFN

	lda #DS31DATA
	sta kernel			;kernel and sound_mode get refreshed
	lda #DS31DATA			;from the ARM each frame
	sta sound_mode
	lda #DS31DATA
	sta audv0
	lda #DS31DATA
	sta audc0
	lda #DS31DATA
	sta audf0
	lda #DS31DATA
	sta audv1
	lda #DS31DATA
	sta audc1
	lda #DS31DATA
	sta audf1

	lda sk_command			;<SaveKey> block of code
	bmi write_to_save_key		;<SaveKey> preforms SaveKey operations one byte at a time each frame
	bne read_from_save_key		;<SaveKey> to maintain the screen, sound will be slightly distorted

	lda #DS31DATA			;test for new save key operation
	beq skip_save_key_operation
	sta sk_command
	tay
	lda #DS31DATA
	beq acknowledge_save_command	;bail on count = 0
	cmp #65
	bcs acknowledge_save_command	;bail on count > 64
	sta sk_count
	lda #DS31DATA
	sta sk_addr_l
	lda #DS31DATA
	sta sk_addr_h
	lda #DS31DATA
	and #63				;wrap offset into 0-63 sk_RAM buffer range
	sta sk_offset
	clc
	adc sk_count
	cmp #65
	bcs acknowledge_save_command	;bail on access outside sk_RAM
	tya
	bpl read_from_save_key

	ldx #0
loop_DD_to_sk_RAM			;load sk_RAM buffer with data from ARM
	lda #DS31DATA
	sta sk_RAM,x
	inx
	cpx #64
	bne loop_DD_to_sk_RAM
	beq skip_save_key_operation

read_from_save_key
	jsr read_save_key
	ldx #>_save_data
	stx DSPTR
	lda #<_save_data		;reads can update DD ARM after each byte
	clc
	adc sk_offset
	sta DSPTR
	ldx sk_offset
	lda sk_RAM,x
	sta DSWRITE
	jmp done_savekey_operation

write_to_save_key
	jsr write_save_key

done_savekey_operation
	inc sk_offset
	inc sk_addr_l
	dec sk_count
	bne skip_save_key_operation
acknowledge_save_command
	ldx #0
	stx sk_command
	ldx #>_save_command		;X = 0 here, using this for DSWRITE
	stx DSPTR			;<SaveKey>
	ldy #<_save_command		;<SaveKey>
	sty DSPTR			;<SaveKey>
	stx DSWRITE			;<SaveKey> block of code

skip_save_key_operation
	rts
;@@@@@@@@@@@@@@@@@@@@@@@@ Handle Lower VBlank ARM Call @@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@



;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@ Cross Bank Routine Handler @@@@@@@@@@@@@@@@@@@@@@@@@
call_bank_routine
	lda jump_table_target_bank,x
	sta jump_code_RAM_t_bank
call_bank_routine_sans_bank
	lda jump_table_target_routine_l,x
	sta jump_code_RAM_t_r_l
	lda jump_table_target_routine_h,x
	sta jump_code_RAM_t_r_h
	jmp jump_code_RAM
;@@@@@@@@@@@@@@@@@@@@

jump_table_target_bank			;kernel routines can be located anywhere on any bank
	.byte #<BANK1
	.byte #<BANK1

jump_table_target_routine_l		;each routine gets an entry in the table set
	.byte #<kernel_00
	.byte #<kernel_01

jump_table_target_routine_h
ROUTINE_KERNEL_00 = * - jump_table_target_routine_h	;use this method to create names for manual routine calling
	.byte #>kernel_00
	.byte #>kernel_01

;@@@@@@@@@@@@@@@@@@@@@@@@@ Cross Bank Routine Handler @@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@



;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@ Write Save Key Routine @@@@@@@@@@@@@@@@@@@@@@
;@ 1 byte 1310 cycles (17+ scanlines) including call
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
write_save_key
	jsr setup_save_key
	bcc noSKfound
	ldx #1
	stx sk_detect
	ldx sk_offset
	lda sk_RAM,x
	jsr i2c_txbyte
	jsr i2c_stopwrite
	rts
noSKfound
	ldx #0
	stx sk_detect
done_save_key
	rts
;@@@@@@@@@@@@@@@@@@@@ Write Save Key Routine @@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@ Read Save Key Routine @@@@@@@@@@@@@@@@@@@@@
;@ 1 byte 1736 cycles (23 scanlines) including call
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
read_save_key
	jsr setup_save_key
	bcc noSKfound
	ldx #1
	stx sk_detect
	jsr i2c_stopwrite
	jsr i2c_startread
	ldx sk_offset
	jsr i2c_rxbyte
	sta sk_RAM,x
	jsr i2c_stopread
	rts
;@@@@@@@@@@@@@@@@@@@@@@ Read Save Key Routine @@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@ .SetupSaveKey Routine @@@@@@@@@@@@@@@@@@@@@@
setup_save_key
	jsr i2c_startwrite
	bne exitSK
	clv
	lda sk_addr_h
	jsr i2c_txbyte
	lda sk_addr_l
	jmp i2c_txbyte
exitSK
 	clc
 	rts
;@@@@@@@@@@@@@@@@@@@@@ .SetupSaveKey Routine @@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@ .i2c Routines @@@@@@@@@@@@@@@@@@@@@@@@@@@
i2c_startread
	ldy #%10100001
	.byte $2c
i2c_startwrite
	ldy #%10100000
	lda #24
	sta SWCHA
	lsr
	sta SWACNT
	tya
i2c_txbyte
	eor #$ff
	sec
	rol
i2c_txbyteloop
	tay
	lda #$0
	sta SWCHA
	adc #2
	asl
	asl
	sta SWACNT
	lda #8
	sta SWCHA
	tya
	asl
	bne i2c_txbyteloop
	beq i2c_rxbit
i2c_rxbyte
	bvc i2c_rxskipack
	jsr i2c_txack
i2c_rxskipack
	bit i2c_rxbyte
	lda #1
i2c_rxbyteloop
	tay
i2c_rxbit
	lda #16
	sta SWCHA
	lsr
	sta SWACNT
	nop
	sta SWCHA
	lda SWCHA 
	lsr
	lsr
	lsr
	tya
	rol
	bcc i2c_rxbyteloop
	rts

i2c_stopread
	bvc i2c_stopwrite
	ldy #$80
	jsr i2c_rxbit
i2c_stopwrite
	jsr i2c_txack
	lda #0
	sta SWACNT
	rts

i2c_txack
	lda #0
	sta SWCHA
	lda #12
	sta SWACNT
	asl
	sta SWCHA
	rts
;@@@@@@@@@@@@@@@@@@@@@@@@ .i2c Routines @@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


	org CURRENT_BANK+$0700			;org usage within each bank remains straightforward - use CURRENT_BANK + desired offset
	rorg CURRENT_BANK+$0700			;samples need actual position within ROM, so rorg = org for those


_sample_steel
	INCBIN "/main/samples/sd2.bin"
_sample_steel_size = * - _sample_steel


	org CURRENT_BANK+$0e00
	rorg $f000+$0e00			;rorg also straightforward - use $f000 + desired offset

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 00 Prep @@@@@@@@@@@@@@@@@@@@@@@@@
k_prep_00
k_prep_xx	;the text kernel places its sprites itself
	rts
;@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 00 Prep @@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 01 Prep @@@@@@@@@@@@@@@@@@@@@@@@@
k_prep_01

	ldx test_position		;3		position in index and
	lda calc_rpfp_table,x		;4		table read must come before the WSYNC

	sta WSYNC
	sta HMP1			;3
	and #$0f			;2,5
	tax				;2,7
	lda #AMPLITUDE			;2,9		positioning method while using
	sta AUDV0			;3,12		wave sound
	sta $2d				;3,15
loop_position_p1_2			;
	dex				;2,17
	bpl loop_position_p1_2		;2,19
	sta RESP1			;3,22

	sta WSYNC
	sta HMOVE
	lda #AMPLITUDE
	sta AUDV0

	sta WSYNC
	sta HMCLR
	lda #AMPLITUDE
	sta AUDV0

	rts
;@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 01 Prep @@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


	org CURRENT_BANK+$0f00
	rorg $f000+$0f00


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@ Positioning Table @@@@@@@@@@@@@@@@@@@@@@@@

calc_rpfp_table		;RoughPosition/FinePosition table for position method [22]
	.byte #%00110000
	.byte #%00100000
	.byte #%00010000
	.byte #%00000000
	.byte #%11110000
	.byte #%11100000
	.byte #%11010000
	.byte #%11000000
	.byte #%10110000
	.byte #%10100000
	.byte #%10010000

	.byte #%01110001
	.byte #%01100001
	.byte #%01010001
	.byte #%01000001
	.byte #%00110001
	.byte #%00100001
	.byte #%00010001
	.byte #%00000001
	.byte #%11110001
	.byte #%11100001
	.byte #%11010001
	.byte #%11000001
	.byte #%10110001
	.byte #%10100001
	.byte #%10010001

	.byte #%01110010
	.byte #%01100010
	.byte #%01010010
	.byte #%01000010
	.byte #%00110010
	.byte #%00100010
	.byte #%00010010
	.byte #%00000010
	.byte #%11110010
	.byte #%11100010
	.byte #%11010010
	.byte #%11000010
	.byte #%10110010
	.byte #%10100010
	.byte #%10010010

	.byte #%01110011
	.byte #%01100011
	.byte #%01010011
	.byte #%01000011
	.byte #%00110011
	.byte #%00100011
	.byte #%00010011
	.byte #%00000011
	.byte #%11110011
	.byte #%11100011
	.byte #%11010011
	.byte #%11000011
	.byte #%10110011
	.byte #%10100011
	.byte #%10010011

	.byte #%01110100
	.byte #%01100100
	.byte #%01010100
	.byte #%01000100
	.byte #%00110100
	.byte #%00100100
	.byte #%00010100
	.byte #%00000100
	.byte #%11110100
	.byte #%11100100
	.byte #%11010100
	.byte #%11000100
	.byte #%10110100
	.byte #%10100100
	.byte #%10010100

	.byte #%01110101
	.byte #%01100101
	.byte #%01010101
	.byte #%01000101
	.byte #%00110101
	.byte #%00100101
	.byte #%00010101
	.byte #%00000101
	.byte #%11110101
	.byte #%11100101
	.byte #%11010101
	.byte #%11000101
	.byte #%10110101
	.byte #%10100101
	.byte #%10010101

	.byte #%01110110
	.byte #%01100110
	.byte #%01010110
	.byte #%01000110
	.byte #%00110110
	.byte #%00100110
	.byte #%00010110
	.byte #%00000110
	.byte #%11110110
	.byte #%11100110
	.byte #%11010110
	.byte #%11000110
	.byte #%10110110
	.byte #%10100110
	.byte #%10010110

	.byte #%01110111
	.byte #%01100111
	.byte #%01010111
	.byte #%01000111
	.byte #%00110111
	.byte #%00100111
	.byte #%00010111
	.byte #%00000111
	.byte #%11110111
	.byte #%11100111
	.byte #%11010111
	.byte #%11000111
	.byte #%10110111
	.byte #%10100111
	.byte #%10010111

	.byte #%01111000
	.byte #%01101000
	.byte #%01011000
	.byte #%01001000
	.byte #%00111000
	.byte #%00101000
	.byte #%00011000
	.byte #%00001000
	.byte #%11111000
	.byte #%11101000
	.byte #%11011000
	.byte #%11001000
	.byte #%10111000
	.byte #%10101000
	.byte #%10011000

	.byte #%01111001
	.byte #%01101001
	.byte #%01011001
	.byte #%01001001
	.byte #%00111001
	.byte #%00101001
	.byte #%00011001
	.byte #%00001001
	.byte #%11111001
	.byte #%11101001
	.byte #%11011001
	.byte #%11001001
	.byte #%10111001
	.byte #%10101001
	.byte #%10011001

	.byte #%01111010
	.byte #%01101010
	.byte #%01011010
	.byte #%01001010
	.byte #%00111010
	.byte #%00101010
	.byte #%00011010
	.byte #%00001010
	.byte #%11111010
	.byte #%11101010
	.byte #%11011010
	.byte #%11001010
	.byte #%10111010
	.byte #%10101010
	.byte #%10011010

;@@@@@@@@@@@@@@@@@@@@@@@ Positioning Table @@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@




BANK0_CODE_SIZE = * - BANK_0;
	echo "---- BANK0", BANK0_CODE_SIZE, "bytes"
	echo "---- BANK0", ($fff0 - *), "bytes free"


;@@@@@@@@@@@@@@@ Bank 0 Footer - needed for CDFJ+ to function @@@@@@@@@@@@@@@
	; ROM Pointers
	org $17F0		;This section is only needed in BANK 0
	rorg $FFF0
	DC.B 0, 0, 0, 0		;CDFJ Hotspots
	DC.L C_STACK		;$F4	C Stack
	DC.L C_CODE+1		;$F8	C Code (+1 for THUMB Mode)
	DC.W start		;$FC	Reset
	DC.W start		;$FE	BRK


