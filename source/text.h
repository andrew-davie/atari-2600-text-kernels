#pragma once

#include <stdint.h>

// A text screen in the PlusCart menu's font (font.txt, built into font.h by
// tools/make_font.py), 12 scanlines tall, across all 160 pixels: each frame
// draws half the sprite copies with its own scanline template (see text.cpp
// and tools/gen40.py). Text is laid out in pixels, in one of two ways:
//
//   proportional: each glyph has its own width (1 to 8 pixels) and is
//                 followed by a 1-pixel gap unless the font says otherwise
//   fixed-width:  4-pixel cells, 40 to a line, a gap column then 3 glyph
//                 columns (wide glyphs use their narrow version, or are cut)
//
// A text has a default, and a marker character in the body switches for the
// paragraphs that follow it.

#define TEXT_WIDE 0 // 1: 40 columns, the generated templates (text40.inc); 0: the PlusCart menu kernel, 32 columns
#if TEXT_WIDE
#include "text40cols.h"
#define TEXT_PIXELS 160    // pixels across a line
#define TEXT_ORIGIN ORIGIN40 // screen pixel of layout pixel 0
#else
#define TEXT_PIXELS 128    // 32 cells of 4 pixels, screen pixels 16-143
#define TEXT_ORIGIN 0
#endif
#define TEXT_LINE_MAX 80   // most characters a line can hold (a glyph is at least 2 pixels)
#define TEXT_ROWS 14       // rows on screen; row 0 is the header
#define TEXT_BODY_ROWS (TEXT_ROWS - 1)
#define TEXT_MAX_LINES 128 // wrapped lines of body text

enum {
    TEXT_PROPORTIONAL = 0,
    TEXT_FIXED = 1,
};
// in a body: the paragraphs from here on are laid out this way
#define TEXT_MARK_PROPORTIONAL "\x01"
#define TEXT_MARK_FIXED "\x02"

// Lay out a text: word-wrap it to the line width. Newlines end a paragraph,
// and paragraphs are separated by a blank line. In the header a tab
// right-aligns what follows it. mode is the layout, TEXT_PROPORTIONAL or
// TEXT_FIXED, until a marker in the body says otherwise.
void textSet(const char *header, const char *body, int mode);

// Once a frame, during the overblank: scroll with the joystick (up/down a
// line, left/right a page) and prepare the rows for the kernel
void textUpdate();

// The kernel: draws the screen. Same frame shape as the 3D kernels - call it
// in place of them.
void textKernel();

// EOF
