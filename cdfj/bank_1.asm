	org CURRENT_BANK
	rorg $f000

BANK_1

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@ These routines put at beginning of each bank so all have access @@@@@@@@@@@@@@@@@@@@@
blank_scanlines_1
	sta WSYNC
	dex
	bne blank_scanlines_1			;can use .blank_scanlines in any bank
	rts

blank_scanlines_aud_1				;can use .blank_scanlines_aud in any bank
	sta WSYNC
	lda #AMPLITUDE
	sta AUDV0
	dex
	bne blank_scanlines_aud_1
	rts
;@@@@@@@@@@@@@@@@@@@@@ These routines put at beginning of each bank so all have access @@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@


;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 00: 32-column text @@@@@@@@@@@@@@@@@@@@@@@@
;
; The PlusCart menu kernel (PlusCart.asm, _KERNEL_A and _KERNEL_B, in
; https://github.com/Al-Nafuur/United-Carts-of-Atari), its patched immediates
; now fast fetches from DS0: the ARM writes a parity byte, the header's
; background and text colours, then for each row its glyph lines' 8 sprite
; bytes in the order each line loads them and the next row's two colours,
; stored in the row's blank line (see text.c). Both
; players show three close copies and P0 is re-strobed mid-line; lines A and
; B each draw half the 16 eight-pixel character pairs, alternating down a row
; and swapping every frame (parity), so each pixel is lit on alternate frames.
; 192 lines: 4 setup, 4 of header colour, the header row, a gap line, 13 body
; rows of 13 lines (12 glyph lines and a blank one), 1 blank.

TEXT_BODY_ROWS		= 13

	MAC SLEEP			; cycles (not 1)
	IF {1} & 1
	nop $00
	REPEAT ({1}-3)/2
	nop
	REPEND
	ELSE
	REPEAT ({1})/2
	nop
	REPEND
	ENDIF
	ENDM

	; displays: 00--00--11--11--11----00--00--00--00
	MAC LINE_A			; @14
	ldx #DS0DATA			;2		pair 2
	lda #DS0DATA			;2		pair 4
	sta GRP1			;3	@21
	lda #DS0DATA			;2		pair 0
	sta GRP0			;3	@26
	ldy #DS0DATA			;2		pair 11
	stx.w GRP0			;4	@32
	nop				;2
	ldx #DS0DATA			;2		pair 13
	lda #DS0DATA			;2		pair 6
	sta GRP1			;3	@41
	lda #DS0DATA			;2		pair 8
	sta.w GRP1			;4	@47
	sta RESP0			;3	@50
	sty GRP0			;3	@53
	sta RESP0			;3	@56
	stx.w GRP0			;4	@60
	lda #DS0DATA			;2		pair 15
	sta.w GRP0			;4	@66
	ldx #$80			;2
	stx HMP1			;3	@71
	nop				;2
	sta RESP0			;3	@00
	ENDM

	; displays: --00--00--11--11--1100--00--00--
	MAC LINE_B			; @16
	ldy #DS0DATA			;2		pair 9
	lda #DS0DATA			;2		pair 5
	sta GRP1			;3	@23
	ldx #DS0DATA			;2		pair 7
	lda #DS0DATA			;2		pair 1
	sta GRP0			;3	@30
	lda #DS0DATA			;2		pair 3
	sta GRP0			;3	@35
	lda #DS0DATA			;2		pair 10
	sta.w GRP0			;4	@41
	stx GRP1			;3	@44
	sta RESP0			;3	@47
	sty GRP1			;3	@50
	sta RESP0			;3	@53
	lda #DS0DATA			;2		pair 12
	sta.w GRP0			;4	@59
	lda #DS0DATA			;2		pair 14
	sta GRP0			;3	@64
	ldx #$00			;2
	stx HMP1			;3	@69
	sta.w HMOVE			;4	@73
	sta.w RESP0			;4	@01
	ENDM

	; an A line after a B (from @01) or a row's first (from @00)
	MAC NEXT_A
	SLEEP 13
	LINE_A
	ENDM

	; a B line after an A, or a row's first: HMOVE then P0 back to the left
	MAC NEXT_B
	sta HMOVE			;3	@03
	sta RESP0			;3	@06
	SLEEP 10
	LINE_B
	ENDM

kernel_00
	sta WSYNC			;		line 1: VBLANK on while the sprites are placed
	lda #2
	sta VBLANK
	lda #DS0DATA			;		parity: 0 rows start with A, 1 with B
	sta text_parity
	sta WSYNC			;		line 2: P0 at 6 (RESP0 @23), P1 at 51 (@38)
	lda #3				;2
	sta NUSIZ0			;3	@5
	sta NUSIZ1			;3	@8
	lda #$70			;2
	sta PF0				;3	@13	mask 12 pixels at each side
	lda #$31			;2
	sta CTRLPF			;3	@18
	nop				;2
	sta RESP0			;3	@23
	lda #0				;2
	sta PF1				;3
	sta PF2				;3
	sta.w COLUPF			;4	@34
	sta RESP1			;3	@38
	ldx text_parity			;3		fine moves to bring them to 0 or 3, and 48
	lda text_hmp0,x			;4
	sta HMP0			;3
	lda #$30
	sta HMP1
	sta WSYNC			;		line 3
	sta HMOVE
	lda #0
	sta REFP0
	sta REFP1
	sta GRP0
	sta GRP1
	sta VDELP0
	sta VDELP1
	sta ENAM0
	sta ENAM1
	sta ENABL
	lda #DS0DATA			;		the header's colours, from its style
	sta COLUBK
	lda #DS0DATA
	sta COLUP0
	sta COLUP1
	sta WSYNC			;		line 4
	sta HMCLR
	lda #$C0
	sta HMP0
	lda #$80
	sta HMP1			;		for a first B line
	lda #0
	sta WSYNC
	sta VBLANK			;		lines 5-8 header colour
	ldx #3
	jsr blank_scanlines_1

	jsr text_row			;		the header

	sta WSYNC			;		a gap line

	ldy #TEXT_BODY_ROWS
text_body
	jsr text_row
	dey
	bne text_body

	sta WSYNC			;		a blank line
	rts

; a row: 12 glyph lines from cycle 0 after its WSYNC, then the sprites cleared
; and back to the caller early in the blank 13th line (Y kept)
text_row
	sty text_rows
	lda text_parity
	beq text_row_a
	jmp text_row_b			;		before the WSYNC: timing is free
text_row_a
	sta WSYNC
	SLEEP 14
	LINE_A
	REPEAT 5
	NEXT_B
	NEXT_A
	REPEND
	NEXT_B
	jmp text_row_done
text_row_b
	sta WSYNC
	sta HMOVE			;3	@03
	sta RESP0			;3	@06
	SLEEP 10
	LINE_B
	REPEAT 5
	NEXT_A
	NEXT_B
	REPEND
	NEXT_A
text_row_done
	lda #0				;		by cycle 12 at the latest
	sta GRP0
	sta GRP1
	lda #DS0DATA			;		the next row's colours (its style), in
	sta COLUBK			;		the blank line, before its picture starts
	lda #DS0DATA
	sta COLUP0
	sta COLUP1
	ldy text_rows
	rts

text_hmp0			;		P0: even frames to 0, odd to 3
	.byte #$60, #$30

;@@@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 00: 32-column text @@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 01 Routine @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
kernel_01

_kernel_01_loop				;kernel_01 demontrates the FastJump streams
	sta WSYNC

	lda #AMPLITUDE
	sta AUDV0			;as well as handling wave samples
	tay

	lda #DS0DATA
	sta COLUBK

	lda amp_table1,y
	sta GRP0
	lda amp_table2,y
	sta GRP1

	jmp FASTJMP1
_kernel_01_done

	rts
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ Kernel 01 Routine @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
;@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@

amp_table2
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
	.byte #%00000000
amp_table1
	.byte #%00000000
	.byte #%10000000
	.byte #%11000000
	.byte #%11100000
	.byte #%11110000
	.byte #%11111000
	.byte #%11111100
	.byte #%11111110
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111
	.byte #%11111111









BANK1_CODE_SIZE = * - BANK_1;
	echo "---- BANK1", BANK1_CODE_SIZE, "bytes"
	echo "---- BANK1", ($fff0 - *), "bytes free"
