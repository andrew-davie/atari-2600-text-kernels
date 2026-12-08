#pragma once

// The text kernel's view of the cartridge: vcsLib, the console it runs on,
// and the input it reads each frame. The kernel defines the variables below
// (in text.cpp); a program using it reads them and sets activeSystem, and
// must not define them itself.
//
// A program that already has its own (the input variables, activeSystem with
// SYSTEM_NTSC, SCREEN_Y, NO_INIT) defines TEXTKERNEL_HOST as the header that
// declares them, e.g. -DTEXTKERNEL_HOST='"host.h"': the kernel then uses the
// program's and defines none of its own.
//
// That header may also define TEXTKERNEL_FRAME_HOOK as a function the kernel
// calls once a frame, after reading the controls and just before restarting
// the overblank - while the 6507 is still running the ARM's stream, so the
// function may use vcsLib (a few writes or reads; it is not cycle-critical).

#include <stdint.h>

#ifdef TEXTKERNEL_HOST
#include TEXTKERNEL_HOST
#endif

#include "vcsLib.h" // from the program's vcsLib: put its inc/ on the include path

#ifndef SWCHB
#define SWCHB 0x0282 // the console switches (RIOT); vcsLib defines SWCHA
#endif

// Large buffers go in .noinit so the firmware does not spend start-up time
// clearing them; everything in them is written before it is read. The
// section attribute only exists for the ELF target: an editor's host
// compiler (clang on macOS, say) sees a plain definition.
#ifndef NO_INIT
#if defined(__GNUC__) && defined(__ELF__)
#define NO_INIT __attribute__((section(".noinit")))
#else
#define NO_INIT
#endif
#endif

#ifndef TEXTKERNEL_HOST
// The picture: 160 pixels across, 192 scanlines down on every console. The
// frame is 262 lines on NTSC and PAL60, 312 on PAL (the kernel adds 25 blank
// lines above the picture and 25 below).
#define SCREEN_X 160
#define SCREEN_Y 192

enum System {
    SYSTEM_NTSC,  // 262 lines, NTSC colours
    SYSTEM_PAL,   // 312 lines, PAL colours
    SYSTEM_PAL60, // 262 lines, PAL colours
};
extern System activeSystem; // the console: decides the colours and the frame; NTSC until set

// The controller and console switches, read by the kernel at the end of each
// frame; the previous frame's values are kept so edges can be detected. See
// joystick.h for the macros that decode them.
extern uint8_t swcha, swcha_prev; // joystick directions, active low
extern uint8_t inpt4, inpt4_prev; // left fire button, bit 7, active low
extern uint8_t swchb, swchb_prev; // console switches, active low
#endif

// EOF
