; Music for facey: one frame of SID registers per interrupt, fetched from the REU.
; The server turns a tune into 25 register values for each frame (no tune code
; ever runs on the C64), so nothing here can collide with facey's own memory.
;
; The handler is hooked into the KERNAL interrupt only while music plays and is
; taken out again afterwards; the rest of the time facey runs without it.
;
;   _music_pos   REU address of the first frame (3 bytes, little endian)
;   _music_left  frames still to play (16 bits)
;   _music_skip  0, or n: let every n-th interrupt go by (a 50 Hz tune on a
;                60 Hz machine)
;   _music_on    non-zero while a tune plays
;   _music_duck  loudest volume allowed, 0-15 (0 while he listens to you)
;   _music_frame the registers being played, for the face to dance to: 25 for
;                each chip one after the other
;   _music_chips how many SID chips (1 to 8); a frame has 25 registers for each
;   _music_stride 25 times that: the bytes of one frame in the REU
;   _music_addr_lo/hi  where each chip is (chip 1 is $d400)
; void _music_start(void);  void _music_stop(void);

        .export _music_start, _music_stop
        .export _music_pos, _music_left, _music_skip, _music_on, _music_duck
        .export _music_frame, _music_chips, _music_stride
        .export _music_addr_lo, _music_addr_hi

FRAME   = 25                    ; SID registers $d400-$d418
MAXCHIPS = 8
SID     = $d400
IRQVEC  = $0314

REU_CMD = $df01
REU_C64 = $df02                 ; and $df03
REU_ADR = $df04                 ; three bytes
REU_LEN = $df07                 ; and $df08
REU_CTL = $df0a
FETCH   = $91                   ; execute now, REU to C64

        .bss
_music_on:      .res 1
_music_left:    .res 2
_music_pos:     .res 3
_music_skip:    .res 1
_music_duck:    .res 1
level:          .res 1
count:          .res 1
chip:           .res 1
_music_chips:   .res 1
_music_stride:  .res 1
_music_addr_lo: .res MAXCHIPS
_music_addr_hi: .res MAXCHIPS
frame:
_music_frame:  .res FRAME*MAXCHIPS

        .rodata
; where each chip's registers are in the frame, and where its volume is
srclo:  .byte <(frame+0*FRAME), <(frame+1*FRAME), <(frame+2*FRAME), <(frame+3*FRAME)
        .byte <(frame+4*FRAME), <(frame+5*FRAME), <(frame+6*FRAME), <(frame+7*FRAME)
srchi:  .byte >(frame+0*FRAME), >(frame+1*FRAME), >(frame+2*FRAME), >(frame+3*FRAME)
        .byte >(frame+4*FRAME), >(frame+5*FRAME), >(frame+6*FRAME), >(frame+7*FRAME)
volat:  .byte 24, 24+FRAME, 24+2*FRAME, 24+3*FRAME, 24+4*FRAME, 24+5*FRAME
        .byte 24+6*FRAME, 24+7*FRAME
gates:  .byte 4, 11, 18, 24     ; the registers that silence a chip

        .code

_music_start:
        sei
        lda #0
        sta count
        lda _music_on
        bne started             ; never hook twice
        lda IRQVEC              ; the handler ends by jumping to what was there;
        sta chain+1             ; a plain jmp, patched, because jmp (indirect)
        lda IRQVEC+1            ; misreads a pointer that straddles a page
        sta chain+2
        lda #<handler
        sta IRQVEC
        lda #>handler
        sta IRQVEC+1
        lda #15
        sta _music_duck
        lda #1
        sta _music_on
started: cli
        rts

_music_stop:
        sei
        lda _music_on
        beq stopped
        lda #0
        sta _music_on
        lda chain+1             ; the KERNAL's own handler again
        sta IRQVEC
        lda chain+2
        sta IRQVEC+1
        jsr silence
stopped: cli
        rts

; gates off and volume down, on every chip
silence:
        lda _music_chips
        sta chip
sil1:   dec chip
        ldy chip
        lda _music_addr_lo,y
        sta clr+1
        lda _music_addr_hi,y
        sta clr+2
        ldx #3
sil2:   ldy gates,x
        lda #0
clr:    sta $ffff,y
        dex
        bpl sil2
        lda chip
        bne sil1
        rts

handler:
        lda _music_skip
        beq play
        inc count
        lda count
        cmp _music_skip
        bcc play
        lda #0
        sta count
        jmp done                ; let this one go by

play:   lda #<frame
        sta REU_C64
        lda #>frame
        sta REU_C64+1
        lda _music_pos
        sta REU_ADR
        lda _music_pos+1
        sta REU_ADR+1
        lda _music_pos+2
        sta REU_ADR+2
        lda _music_stride
        sta REU_LEN
        lda #0
        sta REU_LEN+1
        sta REU_CTL             ; both addresses count up
        lda #FETCH
        sta REU_CMD             ; the CPU waits while it runs

        ldy _music_chips        ; every chip's volume, no louder than the duck allows
duck:   ldx volat-1,y
        lda frame,x
        and #$0f
        cmp _music_duck
        bcc loud
        lda _music_duck
loud:   sta level
        lda frame,x
        and #$f0
        ora level
        sta frame,x
        dey
        bne duck

        ldy _music_chips        ; then each chip's 25 registers to where it is
chips:  dey
        lda srclo,y
        sta get+1
        lda srchi,y
        sta get+2
        lda _music_addr_lo,y
        sta put+1
        lda _music_addr_hi,y
        sta put+2
        ldx #FRAME-1            ; downwards: gates after the envelopes
get:    lda $ffff,x
put:    sta $ffff,x
        dex
        bpl get
        cpy #0
        bne chips

        clc                     ; on to the next frame
        lda _music_pos
        adc _music_stride
        sta _music_pos
        bcc counted
        inc _music_pos+1
        bne counted
        inc _music_pos+2
counted:
        lda _music_left
        bne low
        dec _music_left+1
low:    dec _music_left
        lda _music_left
        ora _music_left+1
        beq finished
        jmp done
finished:

        lda #0                  ; the end: silence, and no more fetching
        sta _music_on
        jsr silence
        lda chain+1             ; unhook from inside the handler is safe: the
        sta IRQVEC              ; interrupt is masked while it runs
        lda chain+2
        sta IRQVEC+1
done:
chain:  jmp $ea31
