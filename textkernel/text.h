#pragma once

#include <stdint.h>

// ===========================================================================
// Build switches
// ===========================================================================

// Each can be set from the build instead (-DTEXT_COLUMNS=40, say).

// The kernel: 32 or 40 columns.
//   32: the PlusCart menu kernel, 128 pixels (screen 16-143); fixed-width or
//       proportional text, as TEXT_LAYOUT_PROPORTIONAL says.
//   40: the generated templates (text40.inc), all 160 pixels; fixed-width
//       text only (hardwired: TEXT_LAYOUT_PROPORTIONAL is ignored).
#ifndef TEXT_COLUMNS
#define TEXT_COLUMNS 32
#endif

// The layout with 32 columns:
//   1: proportional allowed - the mode textSet is given and the markers in
//      the body choose, paragraph by paragraph (textdraw.cpp asks for
//      proportional).
//   0: fixed-width throughout, whatever the mode or the markers say.
#ifndef TEXT_LAYOUT_PROPORTIONAL
#define TEXT_LAYOUT_PROPORTIONAL 1
#endif

// ===========================================================================

#if TEXT_COLUMNS == 40
#define TEXT_WIDE 1            // the 40-column kernel
#define TEXT_PROPORTIONAL_OK 0 // fixed-width only
#elif TEXT_COLUMNS == 32
#define TEXT_WIDE 0
#define TEXT_PROPORTIONAL_OK TEXT_LAYOUT_PROPORTIONAL
#else
#error "TEXT_COLUMNS must be 32 or 40"
#endif

// A text screen in the PlusCart menu's font (font.txt, built into font.h by
// tools/make_font.py), 12 scanlines tall, drawn by the kernel TEXT_COLUMNS
// picks (see text.cpp). Text is laid out in pixels, in one of two ways:
//
//   proportional: each glyph has its own width (1 to 8 pixels) and is
//                 followed by a 1-pixel gap unless the font says otherwise
//   fixed-width:  4-pixel cells (32 or 40 to a line), a gap column then 3
//                 glyph columns, from the font's own fixed-width set
//
// A text has a default, and a marker character in the body switches for the
// paragraphs that follow it.

#if TEXT_WIDE
#include "text40cols.h"
#define TEXT_PIXELS 160      // pixels across a line
#define TEXT_ORIGIN ORIGIN40 // screen pixel of layout pixel 0
#else
#define TEXT_PIXELS 128 // 32 cells of 4 pixels, screen pixels 16-143
#define TEXT_ORIGIN 0
#endif
#define TEXT_LINE_MAX 80 // most characters a line can hold (a glyph is at least 2 pixels)
#define TEXT_ROWS 14     // rows on screen; row 0 is the header
#define TEXT_BODY_ROWS (TEXT_ROWS - 1)
#define TEXT_MAX_LINES 320 // wrapped lines of body text

enum {
    TEXT_PROPORTIONAL = 0,
    TEXT_FIXED = 1,
};
// in a body: the paragraphs from here on are laid out this way
#define TEXT_MARK_PROPORTIONAL "\x01"
#define TEXT_MARK_FIXED "\x02"

// Placing text on a line (both layouts):
//   TEXT_BREAK          ends the line, with no blank line after it (an empty
//                       line if the line is empty)
//   TEXT_AT(x)          the text after it starts at pixel x (0-127) of the line
//   TEXT_RIGHT(x)       the text after it, up to the next of these or the
//                       line's end, ends at pixel x (right-aligned)
// TEXT_AT and TEXT_RIGHT are two characters: the marker, then 0x80 | x. They
// don't break words, so text placed with them doesn't wrap at its spaces if
// they are TEXT_HARD_SPACE instead.
#define TEXT_BREAK "\x1c"
#define TEXT_MARK_AT '\x1d'
#define TEXT_MARK_RIGHT '\x1e'
#define TEXT_HARD_SPACE '\x1f' // drawn as a space, but not a word break

// Lay out a text: word-wrap it to the line width. Newlines end a paragraph,
// and paragraphs are separated by a blank line. In the header a tab
// right-aligns what follows it. mode is the layout, TEXT_PROPORTIONAL or
// TEXT_FIXED, until a marker in the body says otherwise (fixed-width
// regardless unless the switches above allow proportional).
void textSet(const char *header, const char *body, int mode);

// Once a frame, during the overblank: scroll with the joystick (up/down a
// line, left/right a page) and prepare the rows for the kernel
void textUpdate();

// Draw body line `line` (counting from 0, as laid out) on the highlight
// background, from the blank line above it to its foot; -1 for none. textSet
// clears it. (The 32-column kernel only.)
void textHighlight(int line);

// A body line's own background, from the blank line above it to its foot:
// the body's, the highlight's or the header's colour, or TEXT_BACK_COLOUR |
// a TIA colour of the caller's choosing (for the TV system in use). textSet resets them all
// to TEXT_BACK_NORMAL; a highlighted line is drawn highlighted whatever this
// says. (The 32-column kernel only.)
enum { TEXT_BACK_NORMAL, TEXT_BACK_HIGHLIGHT, TEXT_BACK_HEADER, TEXT_BACK_COLOUR = 0x100 };
void textLineBack(int line, int back);

// One body line drawn in its own text colour (a TIA colour, for the TV system
// in use); -1 for none. textSet clears it. (The 32-column kernel only.)
void textLineColour(int line, uint8_t colour);

// A footer: the last screen row, fixed while the body scrolls above it (one
// row fewer), drawn on its own background in its own text colour (TIA
// colours, for the TV system in use) and laid out as the header is (a tab
// right-aligns). Empty or null for none; textSet clears it. (The 32-column
// kernel only.)
void textFooter(const char *text, uint8_t back, uint8_t colour);

// A bitmap in a text screen (32 columns only): 128 pixels a line (screen
// 16-143), 16 bytes, bit 7 of byte 0 the left pixel; each line shows half
// its pixels a frame (the two patterns' pairs, swapping each frame), so a lit
// pixel is at half strength. textBitmapPack packs a line (in the overblank)
// into TEXT_BITMAP_BYTES. textKernelBitmap draws the screen as textKernel,
// but with count bitmap lines (ink on back) in place of the first
// rowsReplaced body rows: the header, the bitmap, then the rest of the rows
// (each set up afresh, so 3 lines longer); a bitmap too long for the screen
// is cut short.
#define TEXT_BITMAP_BYTES 19
void textBitmapPack(const uint8_t *bits, uint8_t *out);
void textKernelBitmap(const uint8_t (*lines)[TEXT_BITMAP_BYTES], int count, uint8_t back, uint8_t ink, int rowsReplaced);

// The kernel: draws the screen. Same frame shape as the 3D kernels - call it
// in place of them.
void textKernel();

// EOF
