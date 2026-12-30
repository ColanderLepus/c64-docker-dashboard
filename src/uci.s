; Ultimate Command Interface: see uci.h.
;
; This runs for every byte that comes and goes. It is in assembly because that takes less
; time and memory than what the compiler makes of the same in C.

.export _uci_present, _uci_reset, _uci_text, _uci_run, _uci_find
.export _uci_reply, _uci_reply_len, _uci_status, _uci_timed_out
.import popa
.importzp ptr1

; The registers
CONTROL = $DF1C                 ; write
STATE = $DF1C                   ; read
COMMAND = $DF1D                 ; write
ID = $DF1D                      ; read
REPLY = $DF1E
STATUS = $DF1F

; What to write to CONTROL
PUSH_CMD = $01
DATA_ACC = $02                  ; also a bit of STATE, until it is done
ABORT = $04
CLR_ERR = $08

; Bits of STATE. The highest two say if there is more of the reply and of the status: BIT
; copies these to the flags N and V.
MORE_BLOCKS = $10               ; after this one
READY = $20                     ; there is a block
NOT_IDLE = $30

; The clock of the KERNAL has 3 bytes. One step of the middle one takes 4.27 seconds.
CLOCK_HIGH = $A0
CLOCK_MIDDLE = $A1

; At least 34 seconds, because the firmware itself waits 30 seconds for a silent server.
TIMEOUT = 9

STATUS_SIZE = 40

.bss

_uci_reply:     .res 256
_uci_reply_len: .res 1
_uci_status:    .res STATUS_SIZE
_uci_timed_out: .res 1
start:          .res 1          ; when it started to wait

.code

_uci_text:
        sta ptr1
        stx ptr1+1
        ldy #0
:       lda (ptr1),y
        beq :+
        sta COMMAND
        iny
        bne :-
:       rts

; The last place in both buffers takes everything that does not fit, and then the 0.
_uci_run:
        lda CLOCK_MIDDLE
        sta start
        lda #PUSH_CMD
        sta CONTROL
        ldx #0                  ; the length of the reply
        ldy #0                  ; and of the status
        sty _uci_status         ; there is none if it does not answer

next_block:
        lda STATE
        and #READY
        bne read_reply
        jsr check_time
        bcc next_block
        bcs return_0

read_reply:
        bit STATE
        bpl read_status
        lda REPLY
        sta _uci_reply,x
        inx
        bne read_reply
        dex
        bne read_reply          ; always

read_status:
        bit STATE
        bvc accept
        lda STATUS
        sta _uci_status,y
        cpy #STATUS_SIZE - 1
        beq read_status
        iny
        bne read_status         ; always

accept: lda STATE
        and #MORE_BLOCKS
        pha
        lda #DATA_ACC
        sta CONTROL
:       lda STATE
        and #DATA_ACC
        beq :+
        jsr check_time
        bcc :-
        pla
        bcs return_0
:       pla
        bne next_block

        stx _uci_reply_len
        sta _uci_reply,x        ; 0
        sta _uci_status,y

wait_until_idle:
        lda STATE
        and #NOT_IDLE
        beq return_1
        jsr check_time
        bcc wait_until_idle
return_0:
        lda #0
        beq return
return_1:
        lda #1
return: ldx #0
        rts

_uci_present:
        lda ID
        ora #$80                ; low while an interrupt is pending
        cmp #$C9
        beq return_1
        bne return_0

_uci_reset:
        lda #0
        sta CLOCK_HIGH
        sta _uci_timed_out
        lda CLOCK_MIDDLE
        sta start
        lda #CLR_ERR
        sta CONTROL
        lda STATE
        and #NOT_IDLE
        beq return_1
        lda #ABORT
        sta CONTROL
        bne wait_until_idle     ; always

; To stop the search, the character is put after the reply too, in place of the 0.
_uci_find:
        ldx _uci_reply_len
        sta _uci_reply,x
        pha
        jsr popa
        tax
        pla
:       cmp _uci_reply,x
        beq :+
        inx
        bne :-                  ; always
:       txa
        ldx #0
        rts

; Sets the carry, and gives up, if it took too long. Keeps X and Y.
check_time:
        lda CLOCK_MIDDLE
        sec
        sbc start
        cmp #TIMEOUT
        bcc :+
        lda #ABORT
        sta CONTROL
        sta _uci_timed_out
:       rts
