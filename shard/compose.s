; facey77's inner loop (the C in matrix.h does the same on a PC).
; void __fastcall__ compose_page(uint8_t page);    page 0..3

        .export _compose_page
        .import _shadow, _shadow_colour, _rain, _shade, _order, _reveal

.ifdef SIMTEST
SCREEN = $c000                  ; spare memory, for timing it on a PC
COLOUR = $c400
.else
SCREEN = $0400
COLOUR = $d800
.endif

.macro page base, last
.local loop, hidden, symbol, blank, put, next
loop:   lda _shadow+base,x
        cmp #32
        beq hidden
        cmp #160
        bne symbol
        lda _order+base,x       ; part of the face: surfaced yet?
        cmp _reveal
        bcs hidden
        lda _rain+base,x        ; wear the rain's character in reverse
        cmp #32
        beq blank
        ora #128
        bne put
blank:  txa
        and #7
        ora #160
        bne put
symbol:                         ; hearts, stars and so on show as they are
put:    sta SCREEN+base,x
        lda _shadow_colour+base,x
        sta COLOUR+base,x
        jmp next
hidden: lda _rain+base,x
        sta SCREEN+base,x
        lda _shade+base,x
        sta COLOUR+base,x
next:   inx
        cpx #<last
        bne loop
        rts
.endmacro

_compose_page:
        ldx #0
        cmp #1
        bne not_one
        jmp one
not_one:
        cmp #2
        bne not_two
        jmp two
not_two:
        cmp #3
        bne zero
        jmp three
zero:
        page 0, 256
one:    page 256, 256
two:    page 512, 256
three:  page 768, 72
