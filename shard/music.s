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
;   _music_frame the 25 registers being played, for the face to dance to
; void _music_start(void);  void _music_stop(void);

        .export _music_start, _music_stop
        .export _music_pos, _music_left, _music_skip, _music_on, _music_duck
        .export _music_frame

FRAME   = 25                    ; SID registers $d400-$d418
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
frame:
_music_frame:  .res FRAME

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
        lda #0                  ; silence: gates off, volume down
        sta SID+4
        sta SID+11
        sta SID+18
        sta SID+24
stopped: cli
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
        lda #FRAME
        sta REU_LEN
        lda #0
        sta REU_LEN+1
        sta REU_CTL             ; both addresses count up
        lda #FETCH
        sta REU_CMD             ; the CPU waits while it runs

        lda frame+24            ; the volume, but no louder than the duck allows
        and #$0f
        cmp _music_duck
        bcc loud
        lda _music_duck
loud:   sta level
        lda frame+24
        and #$f0
        ora level
        sta frame+24

        ldx #FRAME-1            ; downwards: gates after the envelopes
copy:   lda frame,x
        sta SID,x
        dex
        bpl copy

        clc                     ; on to the next frame
        lda _music_pos
        adc #FRAME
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
        sta SID+4
        sta SID+11
        sta SID+18
        sta SID+24
        lda chain+1             ; unhook from inside the handler is safe: the
        sta IRQVEC              ; interrupt is masked while it runs
        lda chain+2
        sta IRQVEC+1
done:
chain:  jmp $ea31
