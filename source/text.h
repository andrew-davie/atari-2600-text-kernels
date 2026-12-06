#pragma once

#include <stdint.h>

// A scrolling text screen, 40 columns by 13 rows plus a header row, in the
// PlusCart menu's font: characters 4 pixels wide (3 of glyph and a 1-pixel
// gap) and 12 scanlines tall, drawn with the two player sprites. How the
// kernel manages 40 columns is explained at the top of text.cpp.

#include "text40cols.h" // generated with the kernel's templates: COLS40, ORIGIN40
#define TEXT_COLS COLS40
#define TEXT_ROWS 14       // rows on screen; row 0 is the header
#define TEXT_BODY_ROWS (TEXT_ROWS - 1)
#define TEXT_MAX_LINES 128 // wrapped lines of body text held in RAM

// Lay out a text: the header row with the title at the left and the author
// at the right (cut if they do not both fit), the body word-wrapped into
// TEXT_COLS columns. A newline ends a paragraph and paragraphs are separated
// by a blank line. Scrolls back to the top.
void textSet(const char *title, const char *author, const char *body);

// Once a frame, during the overblank: scroll with the joystick (up and down
// move a line, left and right a page, with auto-repeat) and repack the rows
// for the kernel when the screen has moved.
void textUpdate();

// Draw one frame. Call it once per frame, after vcsStartOverblank() has been
// called (textKernel() ends by calling it again).
void textKernel();

// EOF
