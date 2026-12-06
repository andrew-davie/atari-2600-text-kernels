#pragma once

// textDraw: a 40-column text screen for the Atari 2600 on an ARM cartridge
// (PlusCart, UnoCart, Duo and the like, through vcsLib). Shared definitions
// for the entry point and the text screen.

#include "vcsLib/inc/vcsLib.h"

#ifndef SWCHB
#define SWCHB 0x0282 // the console switches (RIOT); vcsLib defines SWCHA
#endif

// Large buffers go in .noinit so the firmware does not spend start-up time
// clearing them; everything in them is written before it is read. The
// section attribute only exists for the ELF target: an editor's host
// compiler (clang on macOS, say) sees a plain definition.
#if defined(__GNUC__) && defined(__ELF__)
#define NO_INIT __attribute__((section(".noinit")))
#else
#define NO_INIT
#endif

// The picture: 160 pixels across, 192 scanlines down (NTSC and PAL alike here;
// the frame is 262 lines in both, PAL just runs it at 50Hz with PAL colours).
#define SCREEN_X 160
#define SCREEN_Y 192

enum System {
    SYSTEM_NTSC,
    SYSTEM_PAL,
};
extern System activeSystem; // from the firmware's report of the console, at start

// The controller and console switches, read by the kernel at the end of each
// frame; the previous frame's values are kept so edges can be detected. See
// joystick.h for the macros that decode them.
extern uint8_t swcha, swcha_prev;   // joystick directions, active low
extern uint8_t inpt4, inpt4_prev;   // left fire button, bit 7, active low
extern uint8_t swchb, swchb_prev;   // console switches, active low

// EOF
