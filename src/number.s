; Numbers as text, and the other way around: see number.h.

.export _number_text, _number_places, _digits, _digits_value
.importzp sreg, ptr1, ptr2, ptr3, ptr4, tmp1

.bss

_number_places: .res 6          ; the last one stays 0
_digits:        .res 20

.code

; Divides by 10 until nothing is left. The remainders are the digits, the last one first.
_number_text:
        sta ptr1
        stx ptr1+1
        ldy #5
next_digit:
        lda #0
        ldx #16
divide: asl ptr1
        rol ptr1+1
        rol a
        cmp #10
        bcc :+
        sbc #10
        inc ptr1
:       dex
        bne divide
        ora #'0'
        dey
        sta _number_places,y
        lda ptr1
        ora ptr1+1
        bne next_digit

        tya
        pha
        lda #' '
:       dey
        bmi :+
        sta _number_places,y
        bpl :-                  ; always
:       pla
        clc
        adc #<_number_places
        ldx #>_number_places
        bcc :+
        inx
:       rts

value = ptr1                    ; and ptr2
double = ptr3                   ; and ptr4

; For each digit: value = value * 10 + digit
_digits_value:
        sta tmp1
        ldy #0
        sty value
        sty value+1
        sty value+2
        sty value+3
        beq more_digits         ; always
add_digit:
        jsr times_2             ; double = value * 2 + digit
        ldx #0
        lda _digits,y
        iny
        clc
        adc value
        sta double
        txa
        adc value+1
        sta double+1
        txa
        adc value+2
        sta double+2
        txa
        adc value+3
        sta double+3
        jsr times_2             ; value = value * 8 + double
        jsr times_2
        clc
        lda value
        adc double
        sta value
        lda value+1
        adc double+1
        sta value+1
        lda value+2
        adc double+2
        sta value+2
        lda value+3
        adc double+3
        sta value+3
more_digits:
        cpy tmp1
        bne add_digit

        lda value+2             ; where C expects it
        sta sreg
        lda value+3
        sta sreg+1
        lda value
        ldx value+1
        rts

times_2:
        asl value
        rol value+1
        rol value+2
        rol value+3
        rts
