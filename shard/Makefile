# Needs cc65 and a copy of the Ultimate SDK in ../vendor (see ../README.md).
SDK  ?= ../vendor/ultimate-uci-sdk
CL65 ?= cl65
LIB  := $(SDK)/bindings/cc65/build/ultimate.lib

all: play.prg face.prg

face.prg: face_draw.h

%.prg: %.c $(LIB)
	$(CL65) -t c64 -Osir -I $(SDK)/include -o $@ $< $(LIB)

$(LIB):
	$(MAKE) -C $(SDK) lib

clean:
	rm -f *.prg *.o

.PHONY: all clean
