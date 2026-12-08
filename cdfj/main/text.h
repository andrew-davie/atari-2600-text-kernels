#ifndef TEXT_H
#define TEXT_H

#include <stdbool.h>

// A text screen for the CDFJ+ text kernel (kernel_00 in bank_1.asm): the
// PlusCart menu kernel, 128 pixels across, 13 body rows under a header row.
// Text is proportional, or fixed-width in 32 columns.

#define TEXT_COLUMNS 32
#define TEXT_ROWS 14 // rows on screen; row 0 is the header
#define TEXT_BODY_ROWS (TEXT_ROWS - 1)
#define TEXT_MAX_LINES 320 // wrapped lines of body text

// Lay out a text: word-wrap the body to the line, proportional or (fixed)
// fixed-width. Newlines end a
// paragraph, and paragraphs are separated by a blank line. Both strings must
// stay in place: lines are kept as pointers into the body.
void textSet(const char *header, const char *body, bool fixed);

// Colours, per row, as in the ELF version: a style is a background and a
// text colour for each TV type. A marker at the start of a paragraph sets
// the style from there on: TEXT_STYLE(2) "Careful!\n". The number is one
// digit, an index into the style table. A row's colours cover its glyph
// lines and the blank line above it.
typedef struct {
    unsigned char ntscBack, ntscText; // NTSC
    unsigned char palBack, palText;   // PAL and PAL60
} TextStyle;
#define TEXT_STYLE(n) "\x03" #n

// The built-in styles (used until textSetStyles): 0 body (brown), 1 header
// (grey), 2 white on red, 3 black on yellow, 4 white on green
#define TEXT_STYLE_BODY 0
#define TEXT_STYLE_HEADER 1

// Use the program's own style table (kept, not copied); a style number past
// its end draws as style 0. Call before textSet.
void textSetStyles(const TextStyle *styles, int count);

// The header row's style (default TEXT_STYLE_HEADER)
void textSetHeaderStyle(int style);

// Once a frame: scroll with the left joystick (up/down a line, left/right a
// page; the framework's input flags give the repeat)
void textUpdate(void);

// Once a frame, before the kernel: fill the kernel's stream (_text_stream)
// for the next frame and point DS0 at it
void textPack(void);

#endif
