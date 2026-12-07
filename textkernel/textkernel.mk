# The text kernel as a library: include this from a program's makefile.
#
#   include path/to/textkernel/textkernel.mk
#
#   SOURCES += $(TEXTKERNEL_SOURCES)
#   HEADERS += $(TEXTKERNEL_HEADERS)
#   CFLAGS  += $(TEXTKERNEL_CFLAGS)    # -I for these headers, and the switches
#
# The program also needs vcsLib's inc/ on its include path (textkernel.h
# includes "vcsLib.h"). Build switches, both optional (defaults in text.h):
#
#   TEXT_COLUMNS = 32 | 36 | 40
#   TEXT_LAYOUT_PROPORTIONAL = 1 | 0
#   TEXTKERNEL_HOST = host.h   the program's header declaring the input
#                              variables, activeSystem (SYSTEM_NTSC), SCREEN_Y
#                              and NO_INIT, when it defines them itself

TEXTKERNEL_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))

TEXTKERNEL_SOURCES = $(TEXTKERNEL_DIR)/text.cpp
TEXTKERNEL_HEADERS = $(addprefix $(TEXTKERNEL_DIR)/,text.h textkernel.h joystick.h font.h text40.inc text40cols.h)
TEXTKERNEL_CFLAGS = -I$(TEXTKERNEL_DIR) \
	$(if $(TEXT_COLUMNS),-DTEXT_COLUMNS=$(TEXT_COLUMNS)) \
	$(if $(TEXT_LAYOUT_PROPORTIONAL),-DTEXT_LAYOUT_PROPORTIONAL=$(TEXT_LAYOUT_PROPORTIONAL)) \
	$(if $(TEXTKERNEL_HOST),'-DTEXTKERNEL_HOST="$(TEXTKERNEL_HOST)"')
