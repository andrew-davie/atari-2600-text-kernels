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

// Once a frame: scroll with the left joystick (up/down a line, left/right a
// page; the framework's input flags give the repeat)
void textUpdate(void);

// Once a frame, before the kernel: fill the kernel's stream (_text_stream)
// for the next frame and point DS0 at it
void textPack(void);

#endif
