; The face's rectangle fill, in assembly: C wrote one cell at a time, about 250
; cycles a cell, which was too slow to animate to music. This does about 23.
;
; Set f_x, f_y, f_w, f_h, f_code, f_col (bytes, in C), then call fill_go(). It
; fills w by h cells of the screen that screen_to points at with code, and of the
; colour RAM that colour_to points at with col. Nothing is checked: w and h of
; zero do nothing, and the rectangle must lie on the screen.

        .export _fill_go, _cell_go
        .import _screen_to, _colour_to
        .import _f_x, _f_y, _f_w, _f_h, _f_code, _f_col
        .importzp ptr1, ptr2, ptr3

_fill_go:
        lda _f_w
        beq done
        lda _f_h
        beq done
        ldx _f_y
        lda rowlo,x             ; offset = y * 40 + x
        clc
        adc _f_x
        sta ptr3
        lda rowhi,x
        adc #0
        sta ptr3+1
        clc                     ; screen address
        lda _screen_to
        adc ptr3
        sta ptr1
        lda _screen_to+1
        adc ptr3+1
        sta ptr1+1
        clc                     ; colour address
        lda _colour_to
        adc ptr3
        sta ptr2
        lda _colour_to+1
        adc ptr3+1
        sta ptr2+1

rows:   ldy _f_w
        dey
cell:   lda _f_code
        sta (ptr1),y
        lda _f_col
        sta (ptr2),y
        dey
        bpl cell
        clc
        lda ptr1
        adc #40
        sta ptr1
        bcc :+
        inc ptr1+1
:       clc
        lda ptr2
        adc #40
        sta ptr2
        bcc :+
        inc ptr2+1
:       dec _f_h
        bne rows
done:   rts

; One cell: f_x, f_y, f_code, f_col, then cell_go(). Same rules as fill_go.
_cell_go:
        ldx _f_y
        lda rowlo,x
        clc
        adc _f_x
        sta ptr3
        lda rowhi,x
        adc #0
        sta ptr3+1
        clc
        lda _screen_to
        adc ptr3
        sta ptr1
        lda _screen_to+1
        adc ptr3+1
        sta ptr1+1
        ldy #0
        lda _f_code
        sta (ptr1),y
        clc
        lda _colour_to
        adc ptr3
        sta ptr1
        lda _colour_to+1
        adc ptr3+1
        sta ptr1+1
        lda _f_col
        sta (ptr1),y
        rts

        .rodata
rowlo:  .repeat 25, i
        .byte <(i * 40)
        .endrepeat
rowhi:  .repeat 25, i
        .byte >(i * 40)
        .endrepeat
