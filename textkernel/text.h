#pragma once

#include <stdint.h>

// ===========================================================================
// Build switches
// ===========================================================================

// Each can be set from the build instead (-DTEXT_COLUMNS=40, say).

// The kernel: 32, 36 or 40 columns (default 32, with proportional text).
//   32: the PlusCart menu kernel, 128 pixels (screen 16-143); fixed-width or
//       proportional text, as TEXT_LAYOUT_PROPORTIONAL says.
//   36: Omegamatrix's 36-character kernel, 144 pixels (screen 8-151);
//       fixed-width or proportional text, as TEXT_LAYOUT_PROPORTIONAL says.
//       Proportional here is deprecated: it works, but dodging the kernel's
//       undrawn pixels leaves uneven gaps (see the README). Prefer 32 columns
//       for proportional text.
//   40: the generated templates (text40.inc), all 160 pixels; fixed-width
//       text only (hardwired: TEXT_LAYOUT_PROPORTIONAL is ignored).
#ifndef TEXT_COLUMNS
#define TEXT_COLUMNS 32
#endif

// The layout with 32 or 36 columns:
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
#elif TEXT_COLUMNS == 36
#define TEXT_WIDE 0
#define TEXT_PROPORTIONAL_OK TEXT_LAYOUT_PROPORTIONAL
#elif TEXT_COLUMNS == 32
#define TEXT_WIDE 0
#define TEXT_PROPORTIONAL_OK TEXT_LAYOUT_PROPORTIONAL
#else
#error "TEXT_COLUMNS must be 32, 36 or 40"
#endif

// A text screen in the PlusCart menu's font (font.txt, built into font.h by
// tools/make_font.py), 12 scanlines tall, drawn by the kernel TEXT_COLUMNS
// picks (see text.cpp). Text is laid out in pixels, in one of two ways:
//
//   proportional: each glyph has its own width (1 to 8 pixels) and is
//                 followed by a 1-pixel gap unless the font says otherwise
//   fixed-width:  4-pixel cells (32, 36 or 40 to a line), a gap column then 3
//                 glyph columns, from the font's own fixed-width set
//
// A text has a default, and a marker character in the body switches for the
// paragraphs that follow it.

#if TEXT_WIDE
#include "text40cols.h"
#define TEXT_PIXELS 160      // pixels across a line
#define TEXT_ORIGIN ORIGIN40 // screen pixel of layout pixel 0
#elif TEXT_COLUMNS == 36
#define TEXT_PIXELS 144 // 36 cells of 4 pixels, screen pixels 8-151
#define TEXT_ORIGIN 0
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

// Colours, per row: a style is a background and a text colour for each TV
// type. A body line takes the style in force where it was wrapped; a marker
// in the body changes it from the next line on (like the layout markers), so
// put it at the start of a paragraph: TEXT_STYLE(2) "Careful!\n". The style
// number is one digit, an index into the style table. A row's colours cover
// its 12 glyph lines and the blank line above it.
struct TextStyle {
    uint8_t ntscBack, ntscText; // NTSC
    uint8_t palBack, palText;   // PAL and PAL60
};
#define TEXT_STYLE(n) "\x03" #n

// The built-in styles (used until textSetStyles):
//   0 body (blue), 1 header (darker blue), 2 white on red, 3 black on yellow,
//   4 white on green
enum {
    TEXT_STYLE_BODY = 0,
    TEXT_STYLE_HEADER = 1,
};

// Use the program's own style table (kept, not copied); a style number past
// its end draws as style 0. Call before textSet.
void textSetStyles(const TextStyle *styles, int count);

// The header row's style (default TEXT_STYLE_HEADER); the body starts in
// TEXT_STYLE_BODY.
void textSetHeaderStyle(int style);

// Lay out a text: word-wrap it to the line width. Newlines end a paragraph,
// and paragraphs are separated by a blank line. In the header a tab
// right-aligns what follows it. mode is the layout, TEXT_PROPORTIONAL or
// TEXT_FIXED, until a marker in the body says otherwise (fixed-width
// regardless unless the switches above allow proportional).
void textSet(const char *header, const char *body, int mode);

// Once a frame, during the overblank: scroll with the joystick (up/down a
// line, left/right a page) and prepare the rows for the kernel
void textUpdate();

// The kernel: draws the screen. Same frame shape as the 3D kernels - call it
// in place of them. marquee: a header too wide for the line scrolls left a
// pixel every two frames (4 every 8 if fixed-width; on 36 columns a
// proportional header drawn fixed-width while it scrolls), wrapping round (laid out in
// one run, a tab as a space); off, or if the header fits, it stands still.
void textKernel(bool marquee = false);

// EOF
