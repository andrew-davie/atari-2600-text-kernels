// textDraw: the entry point. The firmware calls elf_main() once; it never
// returns. Each pass of the loop draws one frame with the text kernel and then
// handles the joystick while the 6507 runs vcsLib's overblank loop.
//
// How a frame works on these cartridges: the 6507 has no program of its own.
// The ARM feeds it an instruction stream through vcsLib, one bus cycle at a
// time, so every TIA write and every strobe happens at a cycle the ARM chooses.
// The text kernel (text.cpp) is such a stream, cycle-exact from the first
// visible line to the last.

#include "textdraw.h"

#include "jabberwocky.h"
#include "text.h"

// the input, read by the kernel each frame (see textdraw.h)
uint8_t swcha = 0, swcha_prev = 0;
uint8_t inpt4 = 0, inpt4_prev = 0;
uint8_t swchb = 0xFF, swchb_prev = 0xFF;

System activeSystem = SYSTEM_NTSC;

extern "C" int elf_main(uint32_t *args) {

    // The 6507 starts at the top of its address space; put its PC somewhere
    // we drive, then clear the TIA and RIOT RAM.
    vcsJmp3();
    vcsLda2(0);
    for (int i = 0; i < 256; i++)
        vcsSta3((unsigned char)i);

    // The overblank loop is 6507 code vcsLib copies into RIOT RAM. While the
    // 6507 runs it (63 scanlines of vertical blank, including the sync), the
    // ARM is free to prepare the next frame. Starting it here gives the ARM
    // time to set up before the first picture.
    vcsCopyOverblankToRiotRam();
    vcsStartOverblank();

    // the console the firmware found us on: it decides the colours
    auto systemType = args[MP_SYSTEM_TYPE];
    activeSystem = (systemType == ST_NTSC_2600 || systemType == ST_NTSC_7800) ? SYSTEM_NTSC : SYSTEM_PAL;

    // the header row: the title at the left, the author at the right
    textSet("Jabberwocky\tLewis Carroll", jabberwocky, TEXT_PROPORTIONAL); // the tab right-aligns the author

    while (true) {
        textKernel(); // the picture: ends by restarting the overblank loop
        textUpdate(); // during the overblank: scrolling, and repacking the rows if it moved
    }
}

// EOF
