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

#include "text.h"

// The text shown: 1 Franklin's letter on the choice of a mistress, 2 Three
// Men in a Boat (Jerome), 3 and 4 two tales from the Decameron (Boccaccio):
// Peronella and the vat, the abbess and the breeches, 5 1601 (Twain), 6 a
// BASIC listing (GUESS, from Ahl's BASIC Computer Games), 7 Python (Norvig's
// spelling corrector), 8 If-- (Kipling), 9 the man in the arena
// (Roosevelt), 10 ten modern quotations
#define SAMPLE_TEXT 10

#if SAMPLE_TEXT == 1
#include "franklin.h"
#define SAMPLE_HEADER "On Choosing a Mistress\tFranklin" // the tab right-aligns the author
#define SAMPLE_BODY franklin
#elif SAMPLE_TEXT == 2
#include "threemen.h"
#define SAMPLE_HEADER "Three Men in a Boat\tJerome"
#define SAMPLE_BODY threeMen
#elif SAMPLE_TEXT == 3
#include "peronella.h"
#define SAMPLE_HEADER "Peronella's Vat\tBoccaccio"
#define SAMPLE_BODY peronella
#elif SAMPLE_TEXT == 4
#include "abbess.h"
#define SAMPLE_HEADER "The Abbess's Coif\tBoccaccio"
#define SAMPLE_BODY abbess
#elif SAMPLE_TEXT == 5
#include "twain1601.h"
#define SAMPLE_HEADER "1601\tMark Twain"
#define SAMPLE_BODY twain1601
#elif SAMPLE_TEXT == 6
#include "guess.h"
#define SAMPLE_HEADER "guess\tAhl, 1978"
#define SAMPLE_BODY guessBas
#elif SAMPLE_TEXT == 7
#include "spellpy.h"
#define SAMPLE_HEADER "spell.py\tNorvig"
#define SAMPLE_BODY spellPy
#elif SAMPLE_TEXT == 8
#include "kiplingif.h"
#define SAMPLE_HEADER "If--\tKipling"
#define SAMPLE_BODY kiplingIf
#elif SAMPLE_TEXT == 9
#include "arena.h"
#define SAMPLE_HEADER "The Man in the Arena\tRoosevelt"
#define SAMPLE_BODY arena
#elif SAMPLE_TEXT == 10
#include "quotes.h"
#define SAMPLE_HEADER "Ten Quotations from the Twentieth Century and After, 1933-2005 ***"
#define SAMPLE_BODY quotes
#else
#error "SAMPLE_TEXT must be 1 to 10"
#endif

// the header names the kernel it was built with, then the text's title
#define STR_(x) #x
#define STR(x) STR_(x)
#if TEXT_PROPORTIONAL_OK
#define KERNEL_NAME STR(TEXT_COLUMNS) " column proportional"
#else
#define KERNEL_NAME STR(TEXT_COLUMNS) " column fixed"
#endif
#define DEMO_HEADER KERNEL_NAME " -- " SAMPLE_HEADER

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

    // the console the firmware found us on: it decides the colours and the frame
    auto systemType = args[MP_SYSTEM_TYPE];
    activeSystem = (systemType == ST_NTSC_2600 || systemType == ST_NTSC_7800) ? SYSTEM_NTSC
                   : systemType == ST_PAL60_2600                                ? SYSTEM_PAL60
                                                                                : SYSTEM_PAL;

    // the header row: the title at the left, the author at the right
    textSet(DEMO_HEADER, SAMPLE_BODY, TEXT_PROPORTIONAL);

    while (true) {
        textKernel(true); // the picture, the header a marquee if too wide: ends by restarting the overblank loop
        textUpdate(); // during the overblank: scrolling, and repacking the rows if it moved
    }
}

// EOF
