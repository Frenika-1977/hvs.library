* This Source Code Form is subject to the Mozilla Public License, v. 2.0.
* If a copy was not distributed with this file, see LICENSE.
# hvs.library 3 - build with bebbo's amiga-gcc (m68k-amigaos-gcc 6.5) and host tests.
#   make            -> out/hvs.library
#   make test       -> host tests (any C99 compiler, HOSTCC)
# Note: gcc 6.5 for m68k miscompiles compose() in h3core.c when optimising; that function
# carries optimize("O0") on the 68k. After any change, compare `out-host/dump_zoom` on the PC
# with tests/DumpZoom on the Amiga (same records).

CC       ?= m68k-amigaos-gcc
HOSTCC   ?= gcc
CFLAGS   := -std=gnu99 -Os -m68020 -fomit-frame-pointer -ffreestanding -fno-builtin -nostdlib -nostartfiles \
            -Wall -Wextra -Werror -Iinclude -Isrc
HOSTFLAGS:= -std=gnu99 -O2 -Wall -Wextra -Iinclude -Isrc -Itests/stub
OBJS     := out/library.o out/h3core.o out/memory.o out/end.o

all: out/hvs.library

out:
	mkdir -p out out-host

out/%.o: src/%.c | out
	$(CC) $(CFLAGS) -c $< -o $@

# end.c must stay last: it marks the end of the resident image
out/hvs.library: $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -Wl,-e,__start -Wl,-Map,out/hvs.map -lgcc -o $@

test:
	mkdir -p out-host
	$(HOSTCC) $(HOSTFLAGS) tests/test_h3core.c src/h3core.c ../core/hvs3_core.c -o out-host/test_h3core
	./out-host/test_h3core
	$(HOSTCC) $(HOSTFLAGS) tests/dump_zoom.c src/h3core.c ../core/hvs3_core.c -o out-host/dump_zoom
	./out-host/dump_zoom > out-host/dump_zoom.txt

dumpzoom68k: | out
	$(CC) -std=gnu99 -O2 -m68020 -Wall -Iinclude -Isrc tests/dump_zoom.c src/h3core.c ../core/hvs3_core.c -o out/DumpZoom

clean:
	rm -rf out out-host

.PHONY: all test clean dumpzoom68k
