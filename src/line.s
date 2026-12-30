; Draws a row of the screen: see line.h.

.export _line_start, _line_add, _line_column, _line_right, _line_codes, _line_end
.export _screen_codes
.import popa, popax
.importzp ptr1, ptr2, tmp1

SCREEN = $0400
COLORS = $D800
WIDTH = 40

BLANK = $20                     ; a screen code

.bss

line:           .res 2          ; where the row is on the screen
length:         .res 1          ; what is drawn so far
reverse:        .res 1          ; added to every screen code
right:          .res 1          ; where the part at the right starts
right_color:    .res 1

.rodata

; The C64 has no \ _ ` { | } and ~, so these get the code of something that looks like it.
; The table starts with the code of @.
_screen_codes = * - $40
        .byte $00, $41, $42, $43, $44, $45, $46, $47, $48, $49, $4A, $4B, $4C, $4D, $4E, $4F
        .byte $50, $51, $52, $53, $54, $55, $56, $57, $58, $59, $5A, $1B, $2F, $1D, $1E, $64
        .byte $27, $01, $02, $03, $04, $05, $06, $07, $08, $09, $0A, $0B, $0C, $0D, $0E, $0F
        .byte $10, $11, $12, $13, $14, $15, $16, $17, $18, $19, $1A, $1B, $5D, $1D, $2D, $3F

.code

_line_start:
        sta reverse
        jsr popa
        sta tmp1                ; row * 40 = (row * 4 + row) * 8
        asl a
        asl a
        adc tmp1
        asl a                   ; up to here, it fits in a byte
        ldx #0
        stx length
        stx line+1
        asl a
        rol line+1
        asl a
        rol line+1
        sta line
        lda line+1
        ora #>SCREEN
        sta line+1
        lda #WIDTH
        sta right
        rts

_line_right:
        sta ptr1
        stx ptr1+1
        ldy #<-1
:       iny
        lda (ptr1),y
        bne :-
        sty tmp1                ; the length of the text
        lda #WIDTH
        sec
        sbc tmp1
        sta right
        tay
        dey                     ; there is at least one space before it
        cpy length
        bcs :+
        sty length
:       jsr popa
        sta right_color
        lda right
        jsr fill
        lda ptr1
        ldx ptr1+1

_line_add:
        ldy #WIDTH
        sty tmp1

; Adds the text in A and X, up to the column in tmp1.
add:    sec                     ; so that the same index is right for the text and the line
        sbc length
        sta ptr1
        bcs :+
        dex
:       stx ptr1+1
        jsr use_line
        ldy length
next:   cpy tmp1
        bcs end
        lda (ptr1),y
        beq end
        cmp #$40
        bcc put
        tax
        bmi :+
        lda _screen_codes,x
        bcs put                 ; always
:       lda #'?'                ; not ASCII
put:    ora reverse
        sta (ptr2),y
        iny
        bne next                ; always
end:    sty length
        rts

_line_column:
        pha
        sec
        sbc #1
        sta tmp1
        jsr popax
        jsr add
        pla

; Adds spaces up to the column in A.
fill:   sta tmp1
        jsr use_line
        lda #BLANK
        ora reverse
        ldy length
:       cpy tmp1
        bcs end
        sta (ptr2),y
        iny
        bne :-                  ; always

use_line:
        ldy line
        sty ptr2
        ldy line+1
        sty ptr2+1
        rts

_line_codes:
        sta ptr1
        stx ptr1+1
        jsr use_line
        ldy #WIDTH
        sty length
:       dey
        lda (ptr1),y
        sta (ptr2),y
        tya
        bne :-
        rts

_line_end:
        pha
        lda #WIDTH
        jsr fill
        lda ptr2+1
        clc
        adc #>(COLORS - SCREEN)
        sta ptr2+1
        ldy #WIDTH
        lda right_color
:       cpy right
        beq :+
        dey
        sta (ptr2),y
        bne :-                  ; always
:       pla
:       dey
        sta (ptr2),y
        bne :-
        rts
