# textDraw: a 40-column text screen for the Atari 2600 on an ARM cartridge.
#
#   make            build textdraw.bin (an ELF for the PlusCart family) and
#                   run it in Gopher2600 if present
#   make textdraw.bin
#   make clean
#
# Needs the GNU Arm Embedded toolchain (arm-none-eabi-g++). Gopher2600 is the
# emulator used to develop this; it runs ELF cartridges and emulates the bus
# stuffing the kernel relies on (set GOPHER to its path, or leave it: `make`
# then just builds).

PROJECT = textdraw

# The GNU Arm Embedded toolchain: arm-none-eabi-g++ from the PATH, or from the
# directory TOOLCHAIN names (with its trailing slash), e.g.
#   make TOOLCHAIN=/opt/gcc-arm-none-eabi/bin/
TOOLCHAIN ?= $(if $(shell command -v arm-none-eabi-g++ 2>/dev/null),,$(HOME)/Documents/software/gcc-arm-none-eabi/bin/)
CC = $(TOOLCHAIN)arm-none-eabi
GOPHER ?= $(wildcard ../../Gopher2600/gopher2600_darwin_arm64)

# the text kernel, as a library (see ../textkernel/textkernel.mk)
include ../textkernel/textkernel.mk

SOURCES = textdraw.cpp $(TEXTKERNEL_SOURCES)
HEADERS = textdraw.h threemen.h franklin.h peronella.h abbess.h twain1601.h guess.h spellpy.h kiplingif.h arena.h quotes.h $(TEXTKERNEL_HEADERS)

default: $(PROJECT).bin
ifneq ($(GOPHER),)
	@killall -INT $(notdir $(GOPHER)) 2>/dev/null || true
	nohup $(GOPHER) -tv NTSC $(PROJECT).bin >/dev/null 2>&1 &
	@sleep 1
endif

# Built for the Cortex-M3 (ARMv7-M Thumb-2, soft float): the carts are
# Cortex-M4 but Gopher2600 emulates ARMv7-M without the M4's DSP instructions.
$(PROJECT).bin: $(SOURCES) $(HEADERS) makefile
	$(CC)-g++ -r -s -mlong-calls -fno-exceptions -fno-rtti -mcpu=cortex-m3 -mthumb -mfloat-abi=soft $(SOURCES) -o$(PROJECT).bin -O3 -Wall -IvcsLib/inc $(TEXTKERNEL_CFLAGS) -lgcc
	$(CC)-strip $(PROJECT).bin -d -R.comment -R.ARM.attributes
	# a link against the mock library catches symbols the firmware will not
	# provide (mockstubs.cpp keeps newlib's syscall warnings out of it)
	$(CC)-g++ -mlong-calls -fno-exceptions --specs=nosys.specs -mcpu=cortex-m3 -mthumb -mfloat-abi=soft $(PROJECT).bin mockstubs.cpp -omocked.bin -O3 -Wall -LvcsLib/lib -lvcsMock -lgcc

# regenerate the kernel's templates (../textkernel/tools/gen40.py; the font is
# ../textkernel/tools/make_font.py)
templates:
	cd $(TEXTKERNEL_DIR)/tools && python3 gen40.py

clean:
	rm -f $(PROJECT).bin mocked.bin

.PHONY: default templates clean
