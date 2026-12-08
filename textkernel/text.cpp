#include "text.h"

#include "font.h"
#include "joystick.h"
#include "textkernel.h"

// the input, read by the kernel each frame, and the console (see
// textkernel.h) - unless the program has its own (TEXTKERNEL_HOST)
#ifndef TEXTKERNEL_HOST
uint8_t swcha = 0, swcha_prev = 0;
uint8_t inpt4 = 0, inpt4_prev = 0;
uint8_t swchb = 0xFF, swchb_prev = 0xFF;
System activeSystem = SYSTEM_NTSC;
#endif

// A text screen drawn with the two player sprites by the ARM, which supplies
// the 6507's instruction stream through vcsLib. Three kernels, chosen by
// TEXT_COLUMNS in text.h:
//
// 32 columns: the PlusCart menu kernel (PlusCart.asm
// and cartridge_firmware.c in https://github.com/Al-Nafuur/United-Carts-of-Atari).
// Both players show three close copies and P0 is re-strobed mid-line; two
// scanline patterns, A and B, each draw half the 16 eight-pixel character
// pairs, alternating down a row and swapping every frame, so each pixel is
// drawn on alternate frames across 128 pixels (screen 16-143). The original
// cannot draw three pixel columns; here missile 0 draws them (see the 32
// column packer and lineA), which the bus-stuffed stores make room for.
//
// 36 columns: Omegamatrix's 36-character kernel (see its kernel below), 144
// pixels (screen 8-151), fixed-width text only. Two scanline types each draw
// half the 18 character pairs, alternating down a row and swapping every
// frame; a missile draws the one pixel the sprites cannot. Six other pixels
// no copy reaches: the ball lights one per row, and proportional text steps
// round the rest.
//
// 40 columns: each frame runs one generated scanline template
// (tools/gen40.py) for every glyph line, a cycle-counted stream of strobes and
// bus-stuffed stores drawing 10 sprite copies, each showing the 8 pixels of
// the row bitmap from its own position; the two frames' templates between
// them cover the 160 pixels, except 7 they never draw (gaps where copies do
// not quite meet), which fixed-width text keeps on its blank gap columns.
// For proportional text (not built: 40 columns are fixed-width, see
// BALL_FILL40) the ball can light those: a ball line before each row parks it
// on the gaps that row's text uses (see chooseBalls), and an ENABL store in
// each template lights it line by line. 152 stays dark.
//
// Either way text is laid out in pixels: fixed-width (4-pixel cells), or with
// 32 columns and TEXT_LAYOUT_PROPORTIONAL proportional too (each glyph its own
// width, from font.txt), chosen per text and switchable between paragraphs by
// a marker in the body.

#define ROW_LINES (FONT_HEIGHT + 1) // glyph lines plus the hand-over line between rows

// 192 scanlines: 4 of header colour, the header row, 2 blank, 13 body rows, 4 blank
#define PAD_TOP 4
#define HEADER_GAP 2
#define PAD_BOTTOM (SCREEN_Y - PAD_TOP - HEADER_GAP - TEXT_ROWS * ROW_LINES)
static_assert(PAD_BOTTOM >= 0, "too many text rows for the screen");

// The built-in styles (see TextStyle in text.h): the body in the PlusCart
// menu's blue, the header a darker blue, and a few for emphasis. (On black
// the HMOVE combs at the left and the 36-column kernel's black border would
// vanish; on blue they show.)
static const TextStyle defaultStyles[] = {
    //  NTSC back, text   PAL back, text
    {0x92, 0x08, 0xD2, 0x0A}, // 0 body
    {0x90, 0x0A, 0xB0, 0x0A}, // 1 header
    {0x42, 0x0E, 0x64, 0x0E}, // 2 white on red
    {0x1E, 0x00, 0x2E, 0x00}, // 3 black on yellow
    {0xC2, 0x0E, 0x52, 0x0E}, // 4 white on green
};
static const TextStyle *styles = defaultStyles;
static int styleCount = sizeof defaultStyles / sizeof defaultStyles[0];
static int headerStyle = TEXT_STYLE_HEADER;

void textSetStyles(const TextStyle *table, int count) {
    styles = table;
    styleCount = count;
}

void textSetHeaderStyle(int style) { headerStyle = style; }

// a style's colours on this console
static void styleColours(int style, uint8_t *back, uint8_t *text) {
    const TextStyle &s = styles[style < styleCount ? style : 0];
    bool ntsc = activeSystem == SYSTEM_NTSC;
    *back = ntsc ? s.ntscBack : s.palBack;
    *text = ntsc ? s.ntscText : s.palText;
}

// ---------------------------------------------------------------------------
// the text

// The wrapped body text, each line a string in one buffer (the ARM's RAM is
// tight: a 2D array at the longest possible line would not fit), with each
// line's layout
#ifndef TEXT_BUF_SIZE
#define TEXT_BUF_SIZE 10240
#endif
static char textBuf[TEXT_BUF_SIZE];
static uint16_t lineStart[TEXT_MAX_LINES];
static uint8_t lineFixed[TEXT_MAX_LINES]; // 1: fixed-width, 0: proportional
static uint8_t lineStyle[TEXT_MAX_LINES]; // each line's style (TEXT_STYLE)
static uint8_t wrapStyle; // the style textSet is wrapping in
#define lines(i) (textBuf + lineStart[i])
#define HEADER_MAX 160 // a marquee header may be longer than a line
static char headerLine[HEADER_MAX + 1];
static bool headerFixed;
static int lineCount = 0;
static int scroll = 0;       // first body line on screen
static int scrollShown = -1; // scroll the rows were packed for

static int textFrame = 0;

// The marquee: a header wider than the line scrolls left a pixel every two
// frames (a frame pair draws every pixel once), or a fixed-width header 4
// pixels every 8 frames, wrapping round with
// MARQUEE_GAP pixels between its end and its start again.
#define MARQUEE_GAP 16
static bool marqueeOn = false;  // textKernel's flag
static int headerWidth = 0;     // the header's width laid out in one run (see marqueeBits)
static int marqueeShift = 0;    // pixels scrolled
static bool marqueeLayout = false; // laying out the marquee: no stepping round dark pixels
#if TEXT_COLUMNS == 36
// a proportional marquee loses ink on the undrawn pixels: a proportional
// header that scrolls is drawn fixed-width, whose gap columns stay on them;
// one that fits stays proportional (0: the header is fixed-width anyway)
static int headerWidthProp = 0, headerWidthFixed = 0;
#endif
#define MARQUEE_RUNNING (marqueeOn && headerWidth > TEXT_PIXELS)

// a row's glyph lines as bitmaps (see rowBits)
#define ROW_BYTES 20
typedef uint8_t RowBits[FONT_HEIGHT + 1][ROW_BYTES];
static int marqueeBits(const char *text, bool fixed, RowBits bits, int shift, int period);

// ---------------------------------------------------------------------------
// metrics
//
// Text is measured in pixels from a pen. Proportional: a glyph goes at the
// pen, which moves on its width and then FONT_GAP, unless the glyph is
// flagged FONT_NOSPACE (punctuation that is followed by a space anyway).
// Fixed-width: FIXED_CELL pixels a character, the glyph FIXED_INSET in from
// the cell's left (the gap column first, as the PlusCart menu), drawn from
// the font's fixed-width set (fontFixed[], 3 columns a character).

#define FIXED_CELL 4
#define FIXED_INSET 1
#define FIXED_WIDTH 3 // glyph columns in a cell

static inline const Glyph *glyph(char c) {
    if (c < FONT_FIRST || c > FONT_LAST)
        c = ' ';
    return &font[c - FONT_FIRST];
}

// the art to draw for a character: each layout has its own set
static inline const Glyph *glyphArt(char c, bool fixed) {
    if (c < FONT_FIRST || c > FONT_LAST)
        c = ' ';
    return fixed ? &fontFixed[c - FONT_FIRST] : &font[c - FONT_FIRST];
}

// Proportional glyphs step off the pixels the kernel cannot draw (dodging):
// the 36-column kernel's. (40 columns is fixed-width only: its cells' gap
// columns cover its undrawn pixels.)
#define DODGE_DARK (TEXT_COLUMNS == 36)

#if DODGE_DARK
// The 36-column kernel cannot draw some layout pixels (see pairMask36): a proportional glyph whose ink would land on one moves right until
// none does, and layoutLine then spreads the move over the gaps before it
// (spread36). tuck: the glyph is drawn a pixel left of x (a comma, see rowBits).
static int lastDodge36; // how far layoutFrom's last glyph moved

// 36 columns: the ball lights one of 16, 32 and 48 per row (see the kernel):
// the first glyph of a line whose ink lands on one claims it, and only the
// others are dodged. Reset at the start of each line; the rule depends only on
// what is before a glyph, so laying out a line's start gives the same as the
// whole.
static int ball36 = -1;
#define BALL_FROM36 16
#define BALL_TO36 48

static bool darkHit36(int x, const Glyph *g, int tuck, bool claim = false) {
    // the dark pixels as a bitmap, 8 blank pixels first so a glyph may start
    // left of the line, and each glyph's columns with ink, worked out once:
    // layout runs in the overblank, and Gopher2600 stops an ARM run that goes
    // past its cycle limit, which laying out a whole text at start-up nears
    static uint8_t darkBits[1 + ROW_BYTES + 2];
    static uint8_t inks[FONT_LAST - FONT_FIRST + 1];
    static bool made = false;
    if (!made) {
        static const uint8_t dark[] = {0, 16, 32, 48, 112, 128};
        for (unsigned i = 0; i < sizeof dark; i++)
            darkBits[1 + (dark[i] >> 3)] |= 0x80 >> (dark[i] & 7);
        for (int c = 0; c <= FONT_LAST - FONT_FIRST; c++) {
            unsigned v = 0;
            for (int line = 0; line < FONT_HEIGHT; line++)
                v |= font[c].rows[line];
            inks[c] = (uint8_t)v;
        }
        made = true;
    }
    int left = x - tuck + 8;
    if (left < 0 || left >= 8 * (ROW_BYTES + 1))
        return false;
    unsigned w = (darkBits[left >> 3] << 8 | darkBits[(left >> 3) + 1]) << (left & 7);
    unsigned hit = (w >> 8) & 0xFF & inks[g - font];
    if (!hit)
        return false;
    // the first dark pixel it hits, which may be the ball
    int k = 0;
    while (!(hit & (0x80 >> k)))
        k++;
    int d = x - tuck + k;
    if (d == ball36) {
        hit &= ~(0x80u >> k);
        return hit != 0;
    }
    if (claim && ball36 < 0 && d >= BALL_FROM36 && d <= BALL_TO36 && !(hit & ~(0x80u >> k))) {
        ball36 = d;
        return false;
    }
    return true;
}

static int dodgeDark36(int x, const Glyph *g, int tuck) {
    int from = x;
    while (darkHit36(x, g, tuck, true))
        x++;
    lastDodge36 = x - from;
    return x;
}
#define NEW_LINE36() (ball36 = -1)
#else
#define NEW_LINE36() ((void)0)
#endif

// Lay out n characters (or a whole string, n < 0) from the pen: each one's x
// (if wanted), the right edge of the last glyph in *end, and the pen after
// it is returned. A glyph's advance looks at the character after it (the
// string goes on past n). Careful with loops that scan to a string's end:
// GCC turns a bare one into a call to strlen, which the firmware does not
// provide (the ARM faults, and the mock build can't tell).
static int layoutFrom(int pen, const char *s, int n, uint8_t *x, int *end, bool fixed) {
    int e = pen;
    for (int i = 0; i != n && s[i]; i++) {
        int px;
        if (fixed) {
            px = pen + FIXED_INSET;
            e = px + FIXED_WIDTH;
            pen += FIXED_CELL;
        } else {
            const Glyph *g = glyph(s[i]);
            px = pen;
#if DODGE_DARK
            if (!marqueeLayout) // the marquee moves: its dark pixels are anywhere
                px = dodgeDark36(px, g, s[i] == ',' && px > 0);
#endif
            e = px + g->width;
            pen = e + ((g->flags & FONT_NOSPACE) ? 0 : FONT_GAP);
            // a comma or full stop tucks in a column under an r's arm
            if (s[i] == 'r' && (s[i + 1] == ',' || s[i + 1] == '.'))
                pen--;
        }
        if (x)
            x[i] = (uint8_t)px;
    }
    if (end)
        *end = e;
    return pen;
}

// The pen position of each character of a line in penX (static: the
// firmware's stack is small). A tab draws nothing and moves the pen so that
// the rest ends at the right margin. Returns the line's length.
static uint8_t penX[TEXT_LINE_MAX + 1];

#if DODGE_DARK
// how far each character of the line moved off a dark pixel
static uint8_t dodged36[TEXT_LINE_MAX + 1];

// Character c moved k pixels right off a dark pixel, opening a gap before it.
// Spread the k pixels over the gaps before it instead, back to the line's
// start, a tab or the last character that moved: over the word spaces if
// there are any (the words between move right), else between the letters.
// Each gap takes k / gaps, the rightmost the remainder. If that puts some
// glyph's ink on a dark pixel, the leftmost gap drops out and the rest try
// again; with none left the gap stays where it was.
static void spread36(const char *text, int c, int k) {
    int lo = c;
    while (lo > 0 && text[lo - 1] != '\t' && !dodged36[lo - 1])
        lo--;
    static uint8_t at[TEXT_LINE_MAX + 1], moved[TEXT_LINE_MAX + 1];
    for (int spaces = 1; spaces >= 0; spaces--) {
        int q = 0;
        for (int j = lo; j < c; j++)
            if ((text[j] == ' ') == (spaces == 1) && (spaces || j > lo || lo > 0))
                at[q++] = (uint8_t)j;
        for (int first = 0; first < q; first++) {
            int gaps = q - first, step = 0, g = first, ok = 1;
            for (int j = at[first]; j < c && ok; j++) {
                if (g < q && at[g] == j) {
                    step += k / gaps + (g - first >= gaps - k % gaps ? 1 : 0);
                    g++;
                }
                moved[j] = (uint8_t)(penX[j] + step);
                if (text[j] != ' ')
                    ok = !darkHit36(moved[j], glyph(text[j]), text[j] == ',' && moved[j] > 0);
            }
            if (ok) {
                for (int j = at[first]; j < c; j++)
                    penX[j] = moved[j];
                return;
            }
        }
    }
}
#endif

static int layoutLine(const char *text, bool fixed) {
    int n = 0, pen = 0;
    NEW_LINE36();
    for (; text[n] && n < TEXT_LINE_MAX; n++) { // a long header, not a marquee, is cut short
#if DODGE_DARK
        dodged36[n] = 0;
#endif
        if (text[n] == '\t') {
            int end;
#if DODGE_DARK
            int ball = ball36; // trial layouts must not claim the ball
#endif
            layoutFrom(pen, text + n + 1, -1, 0, &end, fixed);
            int start = pen + (TEXT_PIXELS - end);
            if (start < pen)
                start = pen;
            // laid out from elsewhere, glyphs may step round the 36-column
            // kernel's dark pixels differently (dodgeDark36): back off to fit
            for (; start > pen; start--) {
#if DODGE_DARK
                ball36 = ball;
#endif
                layoutFrom(start, text + n + 1, -1, 0, &end, fixed);
                if (end <= TEXT_PIXELS)
                    break;
            }
#if DODGE_DARK
            ball36 = ball;
#endif
            penX[n] = (uint8_t)pen;
            pen = start;
            continue;
        }
#if DODGE_DARK
        lastDodge36 = 0;
#endif
        pen = layoutFrom(pen, text + n, 1, penX + n, 0, fixed);
#if DODGE_DARK
        if (!fixed && lastDodge36) {
            dodged36[n] = (uint8_t)lastDodge36;
            spread36(text, n, lastDodge36);
        }
#endif
    }
    return n;
}

// ---------------------------------------------------------------------------
// layout

// the end of the stored text; a line that does not fit the buffer is dropped
static int textUsed = 0;

static void storeLine(const char *line, int used, bool fixed) {
    if (textUsed + used + 1 > TEXT_BUF_SIZE)
        return;
    lineStart[lineCount] = (uint16_t)textUsed;
    lineFixed[lineCount] = fixed;
    lineStyle[lineCount] = wrapStyle;
    lineCount++;
    char *dst = textBuf + textUsed;
    for (int i = 0; i < used; i++)
        dst[i] = line[i];
    dst[used] = 0;
    textUsed += used + 1;
}

void textSet(const char *header, const char *body, int mode) {

    int len = 0;
    while (header[len] && len < HEADER_MAX) {
        headerLine[len] = header[len];
        len++;
    }
    headerLine[len] = 0;
    bool fixed = mode == TEXT_FIXED || !TEXT_PROPORTIONAL_OK;
    headerFixed = fixed;
    headerWidth = marqueeBits(headerLine, fixed, 0, 0, 0);
#if TEXT_COLUMNS == 36
    headerWidthProp = fixed ? 0 : headerWidth;
    headerWidthFixed = fixed ? headerWidth : marqueeBits(headerLine, true, 0, 0, 0);
#endif
    marqueeShift = 0;

    // word wrap: fill each line with as many whole words as fit its pixels,
    // breaking a word only if it is longer than a line

    lineCount = 0;
    textUsed = 0;
    wrapStyle = TEXT_STYLE_BODY;
    static char line[TEXT_LINE_MAX + 1];
    int used = 0; // characters on the line
    int pen = 0; // where the next glyph goes
    NEW_LINE36();
    // Spaces at the start of a source line (after a newline or a marker) are
    // kept as indentation, for program listings; elsewhere a run of spaces is
    // one word gap. indent: the line's leading spaces, -1 once a word is on it.
    int indent = 0;

    const char *p = body;
    while (*p && lineCount < TEXT_MAX_LINES) {

        if (*p == '\n') {
            // end of paragraph: flush the line, then a blank line
            if (used)
                storeLine(line, used, fixed);
            used = 0;
            pen = 0;
            NEW_LINE36();
            indent = 0;
            if (lineCount < TEXT_MAX_LINES && p[1])
                storeLine("", 0, fixed);
            p++;
            continue;
        }

        if (*p == TEXT_MARK_PROPORTIONAL[0] || *p == TEXT_MARK_FIXED[0]) {
            // a change of layout: from the next line on
            if (used)
                storeLine(line, used, fixed);
            used = 0;
            fixed = *p == TEXT_MARK_FIXED[0] || !TEXT_PROPORTIONAL_OK;
            pen = 0;
            NEW_LINE36();
            indent = 0;
            p++;
            continue;
        }

        if (*p == TEXT_STYLE(0)[0]) {
            // a change of style: from the next line on
            if (used)
                storeLine(line, used, fixed);
            used = 0;
            pen = 0;
            NEW_LINE36();
            indent = 0;
            p++;
            if (*p >= '0' && *p <= '9')
                wrapStyle = (uint8_t)(*p++ - '0');
            continue;
        }

        if (*p == ' ' || *p == '\t') {
            if (*p == ' ' && indent >= 0 && used < TEXT_LINE_MAX) {
                int end;
                int next = layoutFrom(pen, " ", 1, 0, &end, fixed);
                if (end <= TEXT_PIXELS) {
                    line[used++] = ' ';
                    pen = next;
                    indent++;
                }
            }
            p++;
            continue;
        }

        // a word
        const char *w = p;
        int wlen = 0;
        while (w[wlen] && w[wlen] != ' ' && w[wlen] != '\t' && w[wlen] != '\n' &&
               w[wlen] != TEXT_MARK_PROPORTIONAL[0] && w[wlen] != TEXT_MARK_FIXED[0] &&
               w[wlen] != TEXT_STYLE(0)[0])
            wlen++;

        if (indent < 0) { // a word gap, or a new line if the word does not fit
            int end;
            layoutFrom(layoutFrom(pen, " ", 1, 0, 0, fixed), w, wlen, 0, &end, fixed);
            if (end > TEXT_PIXELS || used + 1 + wlen > TEXT_LINE_MAX) {
                storeLine(line, used, fixed);
                used = 0;
                pen = 0;
            NEW_LINE36();
                if (lineCount >= TEXT_MAX_LINES)
                    break;
            }
        }

        if (used && indent < 0) {
            line[used++] = ' ';
            pen = layoutFrom(pen, " ", 1, 0, 0, fixed);
        }

        for (int i = 0; i < wlen; i++) {
            int end;
            int next = layoutFrom(pen, w + i, 1, 0, &end, fixed);
            if (used == TEXT_LINE_MAX || end > TEXT_PIXELS) { // word longer than a line: break it
                storeLine(line, used, fixed);
                used = 0;
                pen = 0;
            NEW_LINE36();
                if (lineCount >= TEXT_MAX_LINES)
                    break;
                next = layoutFrom(pen, w + i, 1, 0, &end, fixed);
            }
            line[used++] = w[i];
            pen = next;
        }
        indent = -1;
        p = w + wlen;
    }
    if (used && lineCount < TEXT_MAX_LINES)
        storeLine(line, used, fixed);

    scroll = 0;
    scrollShown = -1;
}

// ---------------------------------------------------------------------------
// packing: text -> sprite bytes
//
// Scanline templates generated by tools/gen40.py from the measured TIA
// rules. Each template draws sprite copies at fixed positions, each copy
// showing the 8 pixels of the row from the copy's own position, so copies may
// sit anywhere and overlap. TEMPLATE_INDEX says which template a glyph line
// uses on a given frame parity; the templates used together cover the line.
// A store may sit in a line's tail for the next glyph line's copy: the
// packer then gives it the next line's pixels (negative table entry).
#if TEXT_WIDE
#include "text40.inc"

// per template and row: the 12 glyph lines and the hand-over line, whose
// own copies are blank and whose tail stores carry the next row's first line
//
// They sit in one block with a row of slack after them: GCC ends loops over
// them with a pointer one past the end, a constant the loader relocates, and
// Gopher2600's ELF loader silently drops a relocation outside the memory it
// maps. Without the slack, a buffer ending the last section breaks the loop.
//
// The ball's plans sit there too (see chooseBalls): per template and gap, how
// a ball line parks it, worked out once (packing must fit in the overblank and
// the kernel has no time between stores); per template, phase and row, the
// plan, the ball's enable for the row's first line if the ball line carries
// it, and the enable store's byte for each line; and per template and row
// the phase this frame shows, copied into place before the kernel.
struct BallOp {
    uint8_t c, reg;
    uint8_t jmp, nops; // the padding before it: a jump if set, then nops NOPs
};
struct BallPlan {
    uint8_t x, hm, n; // n 0: the ball line cannot park the ball here
    BallOp ops[5];
};
struct BallRow {
    uint8_t plan, first;
};
// Only proportional text puts pixels on the gaps: fixed-width cells start on
// multiples of 4, so their blank column covers every gap. Without
// proportional text the ball is never planned or shown, and plain hand-over
// lines run between the rows.
#define BALL_FILL40 TEXT_PROPORTIONAL_OK
#define BALL_PHASES 3 // up to 6 gaps, one per frame each, over a row's cycle of frame pairs
NO_INIT static struct {
    uint8_t rows[TEMPLATES40][TEXT_ROWS][FONT_HEIGHT + 1][STORES40];
    uint8_t preRow[TEMPLATES40][STORES40]; // the hand-over line before the first row
    BallPlan ballPlans[TEMPLATES40][16];
    BallRow ball[TEMPLATES40][TEXT_ROWS]; // this frame's
    BallRow phaseBall[TEMPLATES40][BALL_PHASES][TEXT_ROWS];
    uint8_t phaseBytes[TEMPLATES40][BALL_PHASES][TEXT_ROWS][FONT_HEIGHT + 1];
    uint8_t phasePre[TEMPLATES40][BALL_PHASES]; // the line before the first row's
    uint8_t phases[TEXT_ROWS];                   // each row's cycle, 1 to BALL_PHASES
    uint8_t slack[(FONT_HEIGHT + 1) * STORES40];
} packed40;
static auto &rows40 = packed40.rows;
static auto &preRow40 = packed40.preRow;
static auto &ballPlans40 = packed40.ballPlans;
static auto &ball40 = packed40.ball;
static auto &phaseBall40 = packed40.phaseBall;
static auto &phaseBytes40 = packed40.phaseBytes;
static auto &phasePre40 = packed40.phasePre;
static auto &phases40 = packed40.phases;

#endif

// A row's glyph lines as 160-pixel bitmaps (20 bytes, the leftmost pixel in
// bit 7 of the first), plus the blank hand-over line after them. The line is
// laid out once and each glyph's 12 rows are dropped in at its pen position.
// Packing runs in the overblank and must finish inside it, or the 6507 leaves
// the overblank before the ARM is back and the two deadlock: a whole screen
// takes about 14 layouts this way, against 180 laying out every glyph line.
static void rowBits(const char *text, bool fixed, RowBits bits) {
    if (text == headerLine && MARQUEE_RUNNING) {
        marqueeBits(text, fixed, bits, marqueeShift, headerWidth + MARQUEE_GAP);
        return;
    }
    for (int line = 0; line <= FONT_HEIGHT; line++)
        for (int i = 0; i < ROW_BYTES; i++)
            bits[line][i] = 0;
    int n = layoutLine(text, fixed);
    for (int c = 0; c < n; c++) {
        if (text[c] == '\t' || text[c] == ' ')
            continue;
        const Glyph *g = glyphArt(text[c], fixed);
        int px = TEXT_ORIGIN + penX[c];
        if (!fixed && text[c] == ',' && px > 0)
            px--; // drawn a pixel left, into the gap after the previous glyph; spacing unchanged
        int byte = px >> 3, bit = px & 7;
        if (byte >= ROW_BYTES)
            continue;
        bool spill = bit && byte + 1 < ROW_BYTES;
        for (int line = 0; line < FONT_HEIGHT; line++) {
            unsigned v = g->rows[line];
            if (!v)
                continue;
            bits[line][byte] |= v >> bit;
            if (spill)
                bits[line][byte + 1] |= (v << (8 - bit)) & 0xFF;
        }
    }
}

// a glyph's 8 columns at bitmap pixel x (which may be negative), only the
// pixels from lo up to hi
static void plotClipped(RowBits bits, const Glyph *g, int x, int lo, int hi) {
    if (x + 8 <= lo || x >= hi)
        return;
    unsigned m = 0xFF;
    if (x < lo)
        m &= 0xFF >> (lo - x);
    if (x + 8 > hi)
        m &= (0xFF << (x + 8 - hi)) & 0xFF;
    int byte = x >> 3, bit = x & 7;
    bool spill = bit && byte + 1 < ROW_BYTES;
    for (int line = 0; line < FONT_HEIGHT; line++) {
        unsigned v = g->rows[line] & m;
        if (!v)
            continue;
        if (x < 0)
            bits[line][0] |= (uint8_t)(v << -x);
        else {
            bits[line][byte] |= v >> bit;
            if (spill)
                bits[line][byte + 1] |= (v << (8 - bit)) & 0xFF;
        }
    }
}

// The header as a marquee: laid out in one run from pixel 0 (a tab is just
// a space), drawn shift pixels to the left and again a period further right,
// so its start follows its end round. With no bitmap, just measured: the
// right edge of the last glyph is returned. Pens go past 255 here, so the
// x of each glyph comes from its right edge, not penX.
static int marqueeBits(const char *text, bool fixed, RowBits bits, int shift, int period) {
    if (bits)
        for (int line = 0; line <= FONT_HEIGHT; line++)
            for (int i = 0; i < ROW_BYTES; i++)
                bits[line][i] = 0;
    marqueeLayout = true;
    NEW_LINE36();
    int pen = 0, end = 0;
    for (int c = 0; text[c]; c++) {
        const char *s = text[c] == '\t' ? " " : text + c;
        int e;
        pen = layoutFrom(pen, s, 1, 0, &e, fixed);
        if (*s == ' ')
            continue;
        end = e;
        if (!bits)
            continue;
        const Glyph *g = glyphArt(*s, fixed);
        int px = e - (fixed ? FIXED_WIDTH : glyph(*s)->width);
        if (!fixed && *s == ',' && px > 0)
            px--; // as rowBits
        for (int copy = px - shift; copy < TEXT_PIXELS; copy += period)
            plotClipped(bits, g, TEXT_ORIGIN + copy, TEXT_ORIGIN, TEXT_ORIGIN + TEXT_PIXELS);
    }
    marqueeLayout = false;
    return end;
}

static inline uint8_t window(const uint8_t *bits, int x) {
    if (x < 0 || x >= 160)
        return 0;
    unsigned w = bits[x >> 3] << 8;
    if ((x >> 3) + 1 < ROW_BYTES)
        w |= bits[(x >> 3) + 1];
    return (uint8_t)(w >> (8 - (x & 7)));
}

// screen row r's colours (0 is the header), for the rows as packed
static void rowColours(int r, uint8_t *back, uint8_t *text) {
    int line = scrollShown + r - 1;
    styleColours(r == 0 ? headerStyle : line < lineCount ? lineStyle[line] : TEXT_STYLE_BODY, back, text);
}

// the text of screen row r (0 is the header) and its layout
static const char *rowText(int r, bool *fixed) {
    if (r == 0) {
        *fixed = headerFixed;
        return headerLine;
    }
    int line = scroll + r - 1;
    *fixed = line < lineCount ? lineFixed[line] : false;
    return line < lineCount ? lines(line) : "";
}

#if TEXT_WIDE
// The pixels each template draws. Where the two frames' templates overlap (a
// pixel covered by a copy in each), the first template keeps it and the other
// leaves it dark: drawn on both frames it would look brighter than the rest.
// That also matters off the edge: the odd template's copy at 153 runs a pixel
// past 159, which the TIA draws at pixel 0 of the next line from whatever
// that player then holds - the copy at 9, whose last pixel is 16. With 16
// left to the even template that stray pixel is always dark.
static uint8_t drawMask[TEMPLATES40][ROW_BYTES];

// the pixels no copy draws on either frame, which only the ball can light
static uint8_t gaps40[16];
static int gapCount40;

static void makeDrawMasks() {
    uint8_t taken[ROW_BYTES] = {0};
    for (int t = 0; t < TEMPLATES40; t++) {
        uint8_t mine[ROW_BYTES] = {0};
        for (int i = 0; i < STORES40; i++) {
            int x = tables40[t][i];
            if (x < 0)
                x = -1 - x;
            if (x >= BALL40)
                continue; // the ball lights a pixel no copy reaches
            for (int p = x; p < x + 8 && p < 160; p++)
                mine[p >> 3] |= 0x80 >> (p & 7);
        }
        for (int i = 0; i < ROW_BYTES; i++) {
            drawMask[t][i] = mine[i] & ~taken[i];
            taken[i] |= mine[i];
        }
    }
    gapCount40 = 0;
    for (int p = 0; p < 160 && gapCount40 < 16; p++)
        if (!(taken[p >> 3] & (0x80 >> (p & 7))))
            gaps40[gapCount40++] = p;
}

// The ball, per template and row: a ball line before each row (in place of
// the hand-over line) parks it at x for the row, with a strobe completing at
// cycle c and a late HMOVE moving it hm's way. When the template's enable
// store comes after the ball (x below ballFrom40) each line's store lights
// the next line's ball, so the ball line carries the row's first ('first').

// A ball line, after the stores that blank its own copies (done by cycle
// 15): the ball's strobe at c, its enable for the next line at c + 3 if
// needed, P1's last strobe as the template leaves it, and an HMOVE that,
// that late in the line, moves the ball left by max(0, HMBL + shift) (HMBL
// as -8..7) and the players, at HMP $80, not at all (measured in
// Gopher2600). The even template's last store, GRP0 for the next line's
// copy at pixel 0, follows the HMOVE.
static const uint8_t ballHmove40[2] = {71, 69};
static const uint8_t ballShift40[2] = {6, 5};
static const uint8_t ballP1Strobe40[2] = {56, 72};

// the ball line's operations after cycle 15, in cycle order; false if they
// do not fit (overlap, a 1-cycle gap, or past the HMOVE)
static int ballOps(int t, int c, bool first, BallOp *ops) {
    int n = 0;
    ops[n++] = {(uint8_t)c, RESBL, 0, 0};
    if (first)
        ops[n++] = {(uint8_t)(c + 3), ENABL, 0, 0};
    int h = ballHmove40[t], s = ballP1Strobe40[t];
    if (s < h) {
        int i = n++;
        for (; i > 0 && ops[i - 1].c > s; i--)
            ops[i] = ops[i - 1];
        ops[i] = {(uint8_t)s, RESPONE, 0, 0};
        ops[n++] = {(uint8_t)h, HMOVE, 0, 0};
    } else {
        ops[n++] = {(uint8_t)h, HMOVE, 0, 0};
        ops[n++] = {(uint8_t)s, RESPONE, 0, 0};
    }
    int cyc = 15;
    for (int i = 0; i < n; i++) {
        int gap = ops[i].c - 3 - cyc;
        if (gap < 0 || gap == 1)
            return 0;
        ops[i].jmp = gap & 1;
        ops[i].nops = (gap - 3 * (gap & 1)) / 2;
        cyc = ops[i].c;
    }
    return n;
}

// how template t's ball line parks the ball at x (n 0 if it cannot)
static void planBall(int t, int x, BallPlan &b) {
    int k = ballShift40[t];
    b.x = x;
    b.n = 0;
    for (int c = (x + 64 + 2) / 3;; c++) {
        int m = 3 * c - 64 - x; // pixels to move left
        if (m > 7 + k)
            return;
        int n = ballOps(t, c, x < ballFrom40[t], b.ops);
        if (!n)
            continue;
        b.n = n;
        b.hm = m ? ((m - k) & 15) << 4 : 0x80;
        return;
    }
}

static inline bool pixelOn(const uint8_t *bits, int x) { return (bits[x >> 3] << (x & 7)) & 0x80; }

// Choose a row's balls. Each frame's ball lights one gap per row, and a gap
// lit on one frame in two matches the text. A row whose text uses at most
// two of the gaps the ball lines reach gets them that way. A row that uses
// more cycles through phases, one per pair of frames: with N gaps, (N + 1) / 2
// phases (at most BALL_PHASES), every gap lit on at least one of them, the
// spare frames going to the gaps the row uses most, never more than one frame
// in two. A gap lit less often looks dimmer and flickers, but shows.
static void chooseBalls(const RowBits bits, int row) {
    int count[16], order[16], n = 0;
    for (int i = 0; i < gapCount40; i++) {
        count[i] = 0;
        for (int line = 0; line < FONT_HEIGHT; line++)
            count[i] += pixelOn(bits[line], gaps40[i]);
        if (count[i] && (ballPlans40[0][i].n || ballPlans40[1][i].n))
            order[n++] = i;
    }
    // the most used first; a gap only one template reaches before its peers
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0; j--) {
            int a = order[j - 1], b = order[j];
            bool aOne = !ballPlans40[0][a].n || !ballPlans40[1][a].n;
            bool bOne = !ballPlans40[0][b].n || !ballPlans40[1][b].n;
            if (count[a] > count[b] || (count[a] == count[b] && aOne >= bOne))
                break;
            order[j - 1] = b;
            order[j] = a;
        }
    int phases = n <= 2 ? 1 : (n + 1) / 2;
    if (phases > BALL_PHASES)
        phases = BALL_PHASES;
    int slot[TEMPLATES40][BALL_PHASES], uses[16] = {0};
    for (int t = 0; t < TEMPLATES40; t++)
        for (int p = 0; p < BALL_PHASES; p++)
            slot[t][p] = -1;
    // a free slot for gap g: on template t if given, else on either
    auto take = [&](int g, int onlyT) {
        for (int p = 0; p < phases; p++)
            for (int t = 0; t < TEMPLATES40; t++) {
                if ((onlyT >= 0 && t != onlyT) || slot[t][p] >= 0 || !ballPlans40[t][g].n)
                    continue;
                slot[t][p] = g;
                uses[g]++;
                return t;
            }
        return -1;
    };
    // every gap once, those only one template reaches first
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) {
            int g = order[i];
            bool one = !ballPlans40[0][g].n || !ballPlans40[1][g].n;
            if (one == (pass == 0) && !uses[g])
                take(g, -1);
        }
    // then the spare frames, most used gap first, keeping each gap on one
    // template (lit every other frame) where it can
    for (int i = 0; i < n; i++) {
        int g = order[i];
        while (uses[g] < phases) {
            int home = -1;
            for (int t = 0; t < TEMPLATES40 && home < 0; t++)
                for (int p = 0; p < phases; p++)
                    if (slot[t][p] == g)
                        home = t;
            if (take(g, home) < 0 && take(g, -1) < 0)
                break;
        }
    }
    phases40[row] = phases;
    for (int t = 0; t < TEMPLATES40; t++) {
        int idle = 0; // a ball line for a slot with nothing to light still parks the ball somewhere
        while (!ballPlans40[t][idle].n)
            idle++;
        for (int p = 0; p < phases; p++) {
            int g = slot[t][p];
            BallRow &b = phaseBall40[t][p][row];
            b.plan = g >= 0 ? g : idle;
            b.first = g >= 0 && gaps40[g] < ballFrom40[t] && pixelOn(bits[0], gaps40[g]) ? 2 : 0;
            if (g < 0)
                b.plan |= 0x80; // dark
        }
    }
}

// the ball's enable byte for a line in phase p (0 when the slot is dark)
static inline uint8_t ballByte(int t, const BallRow &b, const uint8_t *own, const uint8_t *next) {
    if (b.plan & 0x80)
        return 0;
    int x = gaps40[b.plan];
    return pixelOn(x >= ballFrom40[t] ? own : next, x) ? 2 : 0;
}

// A store's byte: a copy's 8 pixels.
static void packLine40(uint8_t *out, int t, const uint8_t *own, const uint8_t *next) {
    for (int i = 0; i < STORES40; i++) {
        int x = tables40[t][i];
        if (x == BALL40)
            out[i] = 0; // the ball's, put in place each frame (selectBalls)
        else if (x >= 0)
            out[i] = window(own, x) & window(drawMask[t], x);
        else
            out[i] = window(next, -1 - x) & window(drawMask[t], -1 - x);
    }
}

// pack a row: its glyph lines, then the hand-over line that leads into the
// next row's first line (the ball line takes its stores for the next line);
// the ball's enable bytes per phase, put in place each frame (selectBalls)
static void packRow40(const RowBits bits, const uint8_t *nextFirst, int row) {
    for (int t = 0; t < TEMPLATES40; t++) {
        for (int line = 0; line < FONT_HEIGHT; line++)
            packLine40(rows40[t][row][line], t, bits[line], bits[line + 1]);
        packLine40(rows40[t][row][FONT_HEIGHT], t, bits[FONT_HEIGHT], nextFirst);
        for (int p = 0; BALL_FILL40 && p < phases40[row]; p++)
            for (int line = 0; line <= FONT_HEIGHT; line++)
                phaseBytes40[t][p][row][line] = ballByte(t, phaseBall40[t][p][row], bits[line],
                                                         line < FONT_HEIGHT ? bits[line + 1] : nextFirst);
    }
}

// the store index of each template's ball enable
static int ballStore40[TEMPLATES40];

// This frame's ball for each row: the phase of its cycle for the frame pair.
static void selectBalls(int t, int pair) {
    for (int r = 0; r < TEXT_ROWS; r++) {
        int p = pair % phases40[r];
        ball40[t][r] = phaseBall40[t][p][r];
        ball40[t][r].plan &= 0x7F;
        for (int line = 0; line <= FONT_HEIGHT; line++)
            rows40[t][r][line][ballStore40[t]] = phaseBytes40[t][p][r][line];
        if (r == 0)
            preRow40[t][ballStore40[t]] = phasePre40[t][p];
    }
}

static void packScreen(int rows = TEXT_ROWS) { // the first rows only: the rest are as packed

    static bool masksMade = false;
    if (!masksMade) {
        makeDrawMasks();
        for (int t = 0; t < TEMPLATES40; t++) {
            for (int i = 0; BALL_FILL40 && i < gapCount40; i++)
                planBall(t, gaps40[i], ballPlans40[t][i]);
            for (int i = 0; i < STORES40; i++)
                if (tables40[t][i] == BALL40)
                    ballStore40[t] = i;
        }
        masksMade = true;
    }

    // two rows' bitmaps, this one and the next (static: the stack is small)
    static RowBits a, b;
    uint8_t(*cur)[ROW_BYTES] = a, (*next)[ROW_BYTES] = b;

    bool fixed;
    const char *text = rowText(0, &fixed);
    rowBits(text, fixed, cur);
    if (BALL_FILL40)
        chooseBalls(cur, 0);
    for (int t = 0; t < TEMPLATES40; t++) { // blank, leading into the header
        packLine40(preRow40[t], t, cur[FONT_HEIGHT], cur[0]);
        for (int p = 0; BALL_FILL40 && p < phases40[0]; p++)
            phasePre40[t][p] = ballByte(t, phaseBall40[t][p][0], cur[FONT_HEIGHT], cur[0]);
    }

    for (int r = 0; r < rows; r++) {
        if (r + 1 < TEXT_ROWS) {
            text = rowText(r + 1, &fixed);
            rowBits(text, fixed, next);
            if (BALL_FILL40)
                chooseBalls(next, r + 1);
        } else
            rowBits("", false, next); // nothing after the last row
        packRow40(cur, next[0], r);
        uint8_t(*swap)[ROW_BYTES] = cur;
        cur = next;
        next = swap;
    }
    scrollShown = scroll;
}

#elif TEXT_COLUMNS == 36
// Omegamatrix's kernel: 18 character pairs a line, each a sprite byte, from
// pixel 8 to 151. Two scanline types (KERNEL_1 and KERNEL_2) each draw nine
// of the pairs, alternating down a row and swapping every frame. A pair's
// byte holds its two 3-pixel glyphs and their gap columns, but some copies sit
// a pixel or two left of their cells, so each byte is taken from a few pixels
// before its pair (pairShift36). Two more bytes a line: the 'morph', a GRP0
// value written while the previous copy is still drawing (pair 0's right
// three pixels, pair 2's left five), and the one pixel pair 0's copy, two
// pixels left, cannot reach (the second glyph's last column, pixel 6), drawn
// by a missile: 2 to light it, 0 not.
#define PAIRS36 18
#define MORPH36 18
#define BIT0_36 19
#define BALL36 20 // the ball's enable on KERNEL_1 lines: 2 to light it, 0 not
#define LINE36 21
static const int8_t pairShift36[PAIRS36] = {-2, -1, 0, -1, 0, -1, 0, 0, 0, 0, 0, 0, 0, -1, 0, -1, 0, -1};
// Layout pixel x is screen pixel x + 7 (pair p's byte starts at layout pixel
// 8p + shift + 1). Measured in Gopher2600 with every byte $FF: layout pixels
// 24, 40, 120 and 136 are drawn by two pairs, on both line types, and would
// look brighter, so the later pair leaves them dark; layout pixels 0, 16, 32,
// 48, 112 and 128 are drawn by none. Fixed-width cells keep their gap column
// on all of these; in proportional text the ball lights one of 16, 32 and 48
// per row (rowBall36) and glyphs step their ink off the others (dodgeDark36).
static const uint8_t pairMask36[PAIRS36] = {0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF,
                                            0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0xFF, 0x7F};
// one block, every line after the one before: a line's stores read the next
// line's first bytes. Two lines of slack, for the last line's (and see rows40).
NO_INIT static struct {
    uint8_t rows[TEXT_ROWS][FONT_HEIGHT][LINE36];
    uint8_t slack[2 * LINE36];
} packed36;
static auto &rows36 = packed36.rows;
static int8_t rowBall36[TEXT_ROWS]; // each row's ball: layout pixel 16, 32 or 48, or -1

static inline bool pixel36(const uint8_t *bits, int x) {
    return x >= 0 && x < 160 && ((bits[x >> 3] << (x & 7)) & 0x80);
}

// the 8 pixels from x, which may be left of the bitmap (packing must fit in
// the overblank: shifts, not a pixel at a time)
static inline uint8_t byte36(const uint8_t *bits, int x) {
    return x < 0 ? window(bits, 0) >> -x : window(bits, x);
}

static void packScreen(int rows = TEXT_ROWS) { // the first rows only: the rest are as packed
    static RowBits bits;
    for (int r = 0; r < rows; r++) {
        bool fixed;
        rowBits(rowText(r, &fixed), fixed, bits);
        rowBall36[r] = fixed ? -1 : (int8_t)ball36; // what laying out the row claimed
#if defined(COVER_TEST) && COVER_TEST == 4
        rowBall36[r] = (int8_t)(BALL_FROM36 + 16 * (r % 3)); // the ball alone, 16 32 48 down the rows
#endif
        for (int line = 0; line < FONT_HEIGHT; line++) {
            uint8_t *g = rows36[r][line];
            for (int pair = 0; pair < PAIRS36; pair++)
#if defined(COVER_TEST) && COVER_TEST == 1
                g[pair] = 0xFF & pairMask36[pair]; // every pixel the kernel can draw
#elif defined(COVER_TEST) && COVER_TEST == 4
                g[pair] = 0;
#else
                g[pair] = byte36(bits[line], 8 * pair + pairShift36[pair] + 1) & pairMask36[pair];
#endif
            g[MORPH36] = (g[0] & 0x07) | (g[2] & 0xF8);
#if defined(COVER_TEST) && COVER_TEST == 1
            g[BIT0_36] = 2;
#elif defined(COVER_TEST) && COVER_TEST == 4
            g[BIT0_36] = 0;
#else
            g[BIT0_36] = pixel36(bits[line], 7) ? 2 : 0;
#endif
#if defined(COVER_TEST) && (COVER_TEST == 1 || COVER_TEST == 4)
            g[BALL36] = 2;
#else
            g[BALL36] = rowBall36[r] >= 0 && pixel36(bits[line], rowBall36[r]) ? 2 : 0;
#endif
        }
    }
    for (int i = 0; i < 2 * LINE36; i++)
        packed36.slack[i] = 0;
    scrollShown = scroll;
}

#else // TEXT_COLUMNS == 32
// The PlusCart menu kernel: each scanline is one of two patterns of 8
// sprite bytes, A drawing character pairs 0 2 4 6 8 11 13 15 and B the rest,
// each byte the 8 pixels of a pair (two 4-pixel cells). The last three pairs
// of pattern A land a pixel right of where they should (late P0 copies), so
// their bytes are taken a pixel further along.
//
// That leaves the first pixel of those three pairs (logical 88, 104 and 120,
// screen 104, 120 and 136) undrawn. They are exactly 16 apart, as missile
// 0's three close copies are with NUSIZ0 = 3, so M0 parked at screen 104
// draws them: on pattern A lines its enable is set before each copy, from the
// three bytes after the pairs (ENAM0 values, 2 = on).
#define PAIRS 16
#define MISSING 3     // the undrawn pixels the missile covers
#define MISSING_X 88  // logical x of the first, then every 16
#define ROW32 (PAIRS + MISSING)
// (with a row of slack after it, as rows40 and for the same reason)
NO_INIT static struct {
    uint8_t rows[TEXT_ROWS][FONT_HEIGHT][ROW32];
    uint8_t slack[FONT_HEIGHT * ROW32];
} packed32;
static auto &rows32 = packed32.rows;

static inline int pairShift(int pair) { return pair >= 11 && (pair & 1) ? 1 : 0; }

static void packScreen(int rows = TEXT_ROWS) { // the first rows only: the rest are as packed
    static RowBits bits;
    for (int r = 0; r < rows; r++) {
        bool fixed;
        rowBits(rowText(r, &fixed), fixed, bits);
        for (int line = 0; line < FONT_HEIGHT; line++) {
            for (int k = 0; k < MISSING; k++) {
                [[maybe_unused]] int x = MISSING_X + 16 * k;
#if defined(COVER_TEST) && (COVER_TEST == 1 || COVER_TEST == 3)
                rows32[r][line][PAIRS + k] = 2;
#else
                rows32[r][line][PAIRS + k] = (bits[line][x >> 3] & (0x80 >> (x & 7))) ? 2 : 0;
#endif
            }
            for (int pair = 0; pair < PAIRS; pair++)
#if defined(COVER_TEST) && COVER_TEST == 3
                rows32[r][line][pair] = 0; // the missile alone
#elif defined(COVER_TEST) && COVER_TEST == 1
                rows32[r][line][pair] = 0xFF; // every pixel the kernel can draw
#elif defined(COVER_TEST) && COVER_TEST == 2
            {   // logical pixel 8 * pair + line % 8 lit, through the packer
                uint8_t sweep[ROW_BYTES] = {0};
                for (int p = 0; p < PAIRS; p++)
                    sweep[p] = line < 8 ? 0x80 >> line : 0;
                rows32[r][line][pair] = window(sweep, pair * 8 + pairShift(pair));
            }
#else
                // a shifted pair's last pixel is the next pair's first, which
                // pattern B draws: drawn by both it would be twice as bright
                rows32[r][line][pair] = window(bits[line], pair * 8 + pairShift(pair)) & (pairShift(pair) ? 0xFE : 0xFF);
#endif
        }
    }
    scrollShown = scroll;
}
#endif

// ---------------------------------------------------------------------------
// input

#define REPEAT_DELAY 15 // frames the stick is held before it repeats
#define REPEAT_RATE 4   // then frames between repeats

// 40 columns: rows alternate templates (see switchLine40)
#ifndef ALTERNATE40
#define ALTERNATE40 (TEXT_WIDE && !BALL_FILL40)
#endif

void textUpdate() {

    static int held = 0;

    int maxScroll = lineCount - TEXT_BODY_ROWS;
    if (maxScroll < 0)
        maxScroll = 0;

    int step = 0;
    if (Joy0_Up)
        step = -1;
    else if (Joy0_Down)
        step = 1;
    else if (Joy0_Left)
        step = -TEXT_BODY_ROWS;
    else if (Joy0_Right)
        step = TEXT_BODY_ROWS;

    if (!step)
        held = 0;
    else {
        bool move = held == 0 || (held >= REPEAT_DELAY && (held - REPEAT_DELAY) % REPEAT_RATE == 0);
        held++;
        if (move) {
            scroll += step;
            if (scroll < 0)
                scroll = 0;
            if (scroll > maxScroll)
                scroll = maxScroll;
        }
    }

    // the marquee steps before an even frame, so each position is shown for
    // a whole frame pair (a fixed header steps 4 pixels every 8 frames);
    // turned off, the header goes back to its start
    bool repack = false;
#if TEXT_COLUMNS == 36
    if (headerWidthProp) {
        bool fixed = marqueeOn && headerWidthProp > TEXT_PIXELS;
        if (fixed != headerFixed) {
            headerFixed = fixed;
            headerWidth = fixed ? headerWidthFixed : headerWidthProp;
            marqueeShift = 0;
            repack = true;
        }
    }
#endif
    if (MARQUEE_RUNNING) {
        if (!(textFrame & (headerFixed ? 7 : 1))) {
            marqueeShift = (marqueeShift + (headerFixed ? 4 : 1)) % (headerWidth + MARQUEE_GAP);
            repack = true;
        }
    } else if (marqueeShift) {
        marqueeShift = 0;
        repack = true;
    }

    // a marquee step changes just the header: packing every row each step
    // can run the ARM past the overblank (36-column proportional did)
    if (scroll != scrollShown)
        packScreen();
    else if (repack)
        packScreen(1);
}

// A PAL console's frame is 312 lines, 50 more than the 262 the overblank and
// the picture make: 25 blank lines above the picture and 25 below. PAL60
// keeps the 262-line frame with PAL colours.
#define PAL_PAD 25
static void palPad() {
    if (activeSystem != SYSTEM_PAL)
        return;
    for (int i = 0; i < PAL_PAD; i++) {
        vcsJmp3(); // as blankFrame: keeps the 6507's address in range
        vcsSta3(WSYNC);
    }
}

// The first frame after textSet: blank, with VBLANK on, the packing left to
// textUpdate in the next overblank. Laying out a whole text and packing a
// screen in one overblank can run past Gopher2600's limit on an ARM run
// (about 1.4 million cycles), which stops the emulation.
static void blankFrame() {
    vcsEndOverblank();
    palPad();
    vcsWrite5(VBLANK, 2);
    palPad();
    for (int i = 0; i < 4 + SCREEN_Y; i++) {
        vcsJmp3();
        vcsSta3(WSYNC);
    }
#ifdef TEXTKERNEL_FRAME_HOOK
    TEXTKERNEL_FRAME_HOOK();
#endif
    vcsStartOverblank();
}

// ---------------------------------------------------------------------------
// kernel
//
// Every line is 76 cycles exactly: after the overblank there are four WSYNCs
// to find the start of a line, and from then on the frame is counted, not
// synchronised. Every line needs a vcsJmp3 (vcsLib's ROM address only rewinds
// on a jump), and no stuffed store may complete at cycle 76.

#if TEXT_WIDE
static inline void templateLine40(int parity, const uint8_t *g) {
    templateLine(TEMPLATE_INDEX(0, parity), g);
}

// a row's 12 glyph lines
static void drawRow40(int row, int parity) {
    for (int line = 0; line < FONT_HEIGHT; line++)
        templateLine40(parity, rows40[TEMPLATE_INDEX(0, parity)][row][line]);
}

// a row's hand-over line: blank itself, its tail stores set up the next row
static void handOverLine40(int row, int parity) {
    templateLine40(parity, rows40[TEMPLATE_INDEX(0, parity)][row][FONT_HEIGHT]);
}

// a plain line: the wrap-round copies from the previous line draw nothing
// a ball line: blank, it parks the ball for the next row (see ballOps) and
// does the template's stores for the next row's first line
static void ballLine40(int row, int parity) {
    int t = TEMPLATE_INDEX(0, parity);
    const BallPlan &b = ballPlans40[t][ball40[t][row].plan];
    uint8_t first = ball40[t][row].first;
    const uint8_t *g = rows40[t][row - 1][FONT_HEIGHT];
    const BallOp *ops = b.ops;
    int n = b.n;
    vcsWrite3(GRP0, 0);    // 3
    vcsWrite3(GRP1, 0);    // 6
    vcsWrite3(ENABL, 0);   // 9
    vcsWrite3(HMBL, b.hm); // 12
    vcsJmp3();             // 15
    for (int i = 0; i < n; i++) {
        const BallOp &op = ops[i];
        if (op.jmp)
            vcsJmp3();
        if (op.nops)
            vcsNop2n(op.nops);
        if (op.reg == ENABL)
            vcsWrite3(ENABL, first);
        else
            vcsSta3(op.reg);
    }
    if (t == 0) {
        static_assert(TEMPLATES40 == 2, "ball lines are written for frame40's two templates");
        vcsWrite3(GRP0, g[0]); // 74: the even template's store 0 is GRP0 for the next line's pixel 0
        vcsNop2();             // 76
    } else
        vcsNop2n(2); // 76
}

// Rows alternate templates, so the columns a frame leaves dark change from
// row to row and the 30 Hz flicker breaks up into a checkerboard instead of
// vertical bands. The template follows the line of text, not the screen row:
// body row r draws with parity ^ (r & 1) ^ (scroll & 1). Scrolling a line
// moves each line of text up a row, which would otherwise keep the same
// template on the frame after the scroll as the frame before: the same half
// of every letter twice, the other half missing for a frame. With the
// scroll's bit in, each line of text alternates halves on consecutive frames
// whatever the scroll. The header (row 0) does not scroll: parity alone.
// (Not with the ball fill, whose ball lines stand where the switch lines do.)
static_assert(!(ALTERNATE40 && BALL_FILL40), "alternating rows replaces the ball lines");

#ifndef SWITCH_HMP0_40
#define SWITCH_HMP0_40 0xD0 // the late HMOVE's P0 motion: 2 pixels left (measured)
#endif

// the template row r draws with
static inline int rowTemplate40(int r, int parity) {
    if (!ALTERNATE40 || r == 0)
        return parity;
    return parity ^ (r & 1) ^ (scrollShown & 1);
}

// A switch line: blank, in place of a row's hand-over line, it parks the
// players where template `to` starts them (startPos40) for the next row. A
// strobe completing at cycle c parks a player at 3c - 63: template 0's P0
// (144) and P1 (105) and template 1's P1 (153) are strobe positions; its P0
// (73) is strobed to 75 and moved 2 left by a late HMOVE, which leaves P1
// (HMP1 $80) where it is. Into template 0 the line ends with that template's
// tail store, GRP0 for the next line's copy at pixel 0, from the hand-over
// bytes of the row before (row - 1), packed with the next row's first line.
// It also sets the next row's colours (rowColours), the background before
// the line's picture starts, so the line itself is in the next row's colour.
static void switchLine40(int row, int to) {
    uint8_t back, text;
    rowColours(row, &back, &text);
    static_assert(TEMPLATES40 == 2, "switch lines are written for frame40's two templates");
    vcsWrite3(GRP0, 0);  // 3
    vcsWrite3(GRP1, 0);  // 6
    vcsWrite3(ENABL, 0); // 9
    if (to == 0) {
        vcsWrite3(COLUBK, back);                       // 12
        vcsWrite3(COLUP0, text);                       // 15
        vcsWrite3(COLUP1, text);                       // 18
        vcsWrite3(COLUPF, text);                       // 21: the ball's
        vcsJmp3();                                     // 24
        vcsJmp3();                                     // 27
        vcsNop2n(13);                                  // 53
        vcsSta3(RESPONE);                              // 56: P1 at 105
        vcsNop2n(5);                                   // 66
        vcsSta3(RESP0);                                // 69: P0 at 144
        vcsNop2();                                     // 71
        vcsWrite3(GRP0, rows40[0][row - 1][FONT_HEIGHT][0]); // 74: the next line's pixel 0
        vcsNop2();                                     // 76
    } else {
        vcsWrite3(COLUBK, back);         // 12
        vcsWrite3(HMP0, SWITCH_HMP0_40); // 15
        vcsWrite3(HMP1, 0x80);           // 18: P1 stays
        vcsWrite3(COLUP0, text);         // 21
        vcsWrite3(COLUP1, text);         // 24
        vcsWrite3(COLUPF, text);         // 27: the ball's
        vcsJmp3();                       // 30
        vcsJmp3();                       // 33
        vcsNop2n(5);                     // 43
        vcsSta3(RESP0);                  // 46: P0 at 75
        vcsNop2n(10);                    // 66
        vcsSta3(HMOVE);                  // 69: P0 2 left, to 73
        vcsSta3(RESPONE);                // 72: P1 at 153
        vcsNop2n(2);                     // 76
    }
}

static void clearLine40() {
    vcsWrite3(GRP0, 0);  // 3
    vcsWrite3(GRP1, 0);  // 6
    vcsWrite3(ENABL, 0); // 9
    vcsJmp3();           // 12
    vcsNop2n(32);        // 76
}

void textKernel(bool marquee) {

    marqueeOn = marquee;

    if (scrollShown < 0) { // just set: packed in the next overblank
        blankFrame();
        return;
    }

    uint8_t headerCol, headerTextCol; // the header row's style; each body row has its own (rowColours)
    rowColours(0, &headerCol, &headerTextCol);

    int parity = textFrame & 1; // which template this frame draws with
    if (BALL_FILL40)
        selectBalls(TEMPLATE_INDEX(0, parity), textFrame >> 1);
    textFrame++;

    vcsEndOverblank();
    palPad();
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);

    // Line 1: TIA setup, three copies of each player (unless the template
    // parks a player with another size), no playfield, sprites blank.
    vcsWrite5(NUSIZ0, startNusiz40[parity][0]); // 5
    vcsWrite5(NUSIZ1, startNusiz40[parity][1]); // 10
    vcsWrite5(CTRLPF, 0);                       // 15
    vcsWrite5(PF0, 0);                          // 20
    vcsWrite5(PF1, 0);                          // 25
    vcsWrite5(PF2, 0);                          // 30
    vcsWrite5(VDELP0, 0);                       // 35
    vcsWrite5(VDELP1, 0);                       // 40
    vcsWrite5(GRP0, 0);                         // 45
    vcsWrite5(GRP1, 0);                         // 50
    vcsJmp3();                                  // 53
    vcsJmp3();                                  // 56
    vcsWrite5(ENAM0, 0);                        // 61
    vcsWrite5(ENAM1, 0);                        // 66
    vcsWrite5(ENABL, 0);                        // 71
    vcsNop2();                                  // 73
    vcsJmp3();                                  // 76

    // Line 2: park the players and the ball where this frame's template
    // expects them. A strobe completing c cycles into the line parks a player
    // at 3c - 63 and the ball at 3c - 64; line 3's HMOVE moves each the
    // pixels on (0 to 2) the strobe cannot reach. The strobes come at cycle
    // 24 or later, after the jumps and the motion registers.
    {
        struct {
            int c, fine;
            uint8_t res;
        } s[3];
        for (int p = 0; p < 2; p++) {
            int pos = startPos40[parity][p];
            s[p].c = (pos + 63) / 3;
            s[p].fine = pos - (3 * s[p].c - 63);
            s[p].res = p ? RESPONE : RESP0;
        }
        int bx = BALL_FILL40 ? gaps40[ball40[TEMPLATE_INDEX(0, parity)][0].plan] : gaps40[0]; // dark if unused
        s[2].c = (bx + 64) / 3;
        s[2].fine = bx - (3 * s[2].c - 64);
        s[2].res = RESBL;
        for (int i = 1; i < 3; i++) // in cycle order
            for (int j = i; j > 0 && s[j].c < s[j - 1].c; j--) {
                auto tmp = s[j];
                s[j] = s[j - 1];
                s[j - 1] = tmp;
            }
        vcsJmp3();
        vcsJmp3(); // 6
        for (int i = 0; i < 3; i++) {
            uint8_t hm = s[i].res == RESP0 ? HMP0 : s[i].res == RESPONE ? HMP1 : HMBL;
            vcsWrite5(hm, ((16 - s[i].fine) & 15) << 4); // right by fine
        } // 21
        int cyc = 21;
        for (int i = 0; i < 3; i++) {
            int gap = s[i].c - 3 - cyc;
            if (gap & 1) {
                vcsJmp3();
                gap -= 3;
            }
            for (; gap > 0; gap -= 2)
                vcsNop2();
            vcsSta3(s[i].res);
            cyc = s[i].c;
        }
        int gap = 76 - cyc;
        if (gap & 1) {
            vcsJmp3();
            gap -= 3;
        }
        for (; gap > 0; gap -= 2)
            vcsNop2();
    }

    // Line 3: colours; A, X and Y loaded with the bus-stuffing masks, which
    // nothing after this may change: on hardware vcsWrite3 takes the bits it
    // cannot stuff from them, so later 5-cycle writes are a NOP and a vcsWrite3
    // (vcsWrite5's LDA would clobber A); the picture on at the end.
    vcsSta3(HMOVE);                   // 3
    vcsWrite5(REFP0, 0);              // 8
    vcsWrite5(REFP1, 0);              // 13
    vcsWrite5(COLUPF, headerTextCol); // 18: the ball
    vcsWrite5(COLUBK, headerCol);     // 23
    vcsWrite5(COLUP0, headerTextCol); // 28
    vcsWrite5(COLUP1, headerTextCol); // 33
    vcsLdaForBusStuff2();             // 35
    vcsLdxForBusStuff2();             // 37
    vcsLdyForBusStuff2();             // 39
    vcsJmp3();                        // 42
    vcsNop2n(13);                     // 68
    vcsNop2(); vcsWrite3(VBLANK, 0);             // 73
    vcsJmp3();                        // 76

    // the visible lines: blank ones, the hand-over line into the header, the header row
    // players at HMP $80 for the ball lines' HMOVEs (see ballOps)
    vcsWrite3(HMP0, 0x80); // 3
    vcsWrite3(HMP1, 0x80); // 6
    vcsJmp3();             // 9
    vcsJmp3();             // 12
    vcsNop2n(32);          // 76
    for (int i = 1; i < PAD_TOP - 1; i++) {
        vcsJmp3();
        vcsJmp3();
        vcsNop2n(35); // 76
    }
    templateLine40(parity, preRow40[TEMPLATE_INDEX(0, parity)]);
    drawRow40(0, parity);

    // the gap under the header, in the body colours, then the header's
    // hand-over line so its tail stores land just before the first body row
    vcsWrite3(GRP0, 0);         // 3: before the copy that wraps to pixel 0
    vcsWrite3(GRP1, 0);         // 6
    vcsWrite3(ENABL, 0);        // 9
    uint8_t backCol, textCol; // the first body row's
    rowColours(1, &backCol, &textCol);
    vcsNop2(); vcsWrite3(COLUBK, backCol); // 14
    vcsNop2(); vcsWrite3(COLUP0, textCol); // 19
    vcsNop2(); vcsWrite3(COLUP1, textCol); // 24: P1 and the ball are blank by now
    vcsNop2(); vcsWrite3(COLUPF, textCol); // 29
    vcsJmp3();                  // 32
    vcsNop2n(22);               // 76
    for (int i = 1; i < HEADER_GAP; i++)
        clearLine40();
    if (BALL_FILL40)
        ballLine40(1, parity);
    else if (ALTERNATE40)
        switchLine40(1, rowTemplate40(1, parity));
    else
        handOverLine40(0, parity);

    for (int r = 1; r < TEXT_ROWS; r++) {
        int t = rowTemplate40(r, parity);
        drawRow40(r, t);
        if (r + 1 < TEXT_ROWS && BALL_FILL40)
            ballLine40(r + 1, parity);
        else if (r + 1 < TEXT_ROWS && ALTERNATE40)
            switchLine40(r + 1, rowTemplate40(r + 1, parity));
        else
            handOverLine40(r, t);
    }

    for (int i = 0; i < PAD_BOTTOM; i++)
        clearLine40();

    vcsWrite5(VBLANK, 2);
    palPad();

    swcha_prev = swcha;
    inpt4_prev = inpt4;
    swcha = vcsRead4(SWCHA);
    vcsNop2();
    inpt4 = vcsRead4(INPT4);
    vcsNop2();
    swchb_prev = swchb;
    swchb = vcsRead4(SWCHB);
    vcsNop2();

#ifdef TEXTKERNEL_FRAME_HOOK
    TEXTKERNEL_FRAME_HOOK(); // the program's own end-of-frame work, while the 6507 still runs the stream
#endif
    vcsStartOverblank();
}

#elif TEXT_COLUMNS == 36

// Omegamatrix's 36-character kernel, the February 2021 version
// (https://forums.atariage.com/topic/317204-36-character-kernel-redux/), its
// 6502 stream as DChristianson's tiamat (https://github.com/DChristianson/tiamat,
// MIT) feeds it from the ARM. P0 is re-strobed four times a line and both
// players show three close copies; HMOVEs at the start and end of KERNEL_1
// lines shift them so the two line types' copies interleave. The missiles
// draw the pixel pair 0 loses: the enable goes on early in a KERNEL_2 line
// and off before its first copy at the right.
//
// Every store is bus-stuffed (vcsWrite3: A, X and Y hold $FF), completing on
// the original's cycle; the loads it no longer needs make room for the ball,
// which lights one of the dark layout pixels 16, 32 and 48 per row
// (rowBall36). The ball is the playfield's colour, black for the border, so
// KERNEL_1 lines turn COLUPF to the text colour at their start (their HMOVE
// comb blacks out the left border anyway) and back to black at cycle 63,
// before the right border; KERNEL_2 lines keep the ball off. Lit on one line
// type, the ball is drawn as often as the sprites' pixels. Each row's ball is
// placed in the line before it: a RESBL strobe, then a fine move by the next
// HMOVE with a temporary HMBL (see endRowA36 and endRowB36), HMBL going back
// to LEFT74_4 (right 4 early in a line, left 4 at its end: no net motion)
// before the HMOVE after. Comments give the cycle a line's stream has
// reached, 76 to a line.
#define RIGHT_8 0x80   // HMxx
#define LEFT74_14 0x60 // HMxx, for an HMOVE at cycle 74
#define LEFT74_4 0xC0
#define LEFT74_8 0x00

static inline void sleep36(int n) {
    if (n & 1) {
        vcsJmp3();
        n -= 3;
    }
    if (n)
        vcsNop2n(n / 2);
}

// KERNEL_1: pairs 1 3 5 8 10 12 13 15 17, and the ball
static inline void kernel1(const uint8_t *g, uint8_t text) {
    vcsSta3(RESP0);              // 3
    vcsSta3(HMOVE);              // 6
    vcsNop2n(2);
    vcsWrite3(ENABL, g[BALL36]); // 13
    vcsWrite3(GRP0, g[1]);       // 16
    vcsWrite3(COLUPF, text);     // 19: the ball's colour
    vcsWrite3(HMBL, LEFT74_4);   // 22: back, after a row's first HMOVE (endRowB36)
    vcsWrite3(GRP1, g[8]);       // 25
    vcsSta3(RESP0);              // 28
    vcsNop2();
    vcsWrite3(GRP0, g[3]);       // 33
    vcsNop2();
    vcsWrite3(GRP0, g[5]);       // 38
    vcsWrite3(HMP1, LEFT74_8);   // 41
    vcsNop2();
    vcsWrite3(GRP0, g[13]);      // 46
    vcsNop2();
    vcsWrite3(GRP1, g[10]);      // 51
    vcsSta3(RESP0);              // 54
    vcsWrite3(GRP1, g[12]);      // 57
    vcsSta3(RESP0);              // 60
    vcsWrite3(COLUPF, 0);        // 63: black again for the right border
    vcsWrite3(GRP0, g[15]);      // 66
    vcsNop2();
    vcsWrite3(GRP0, g[17]);      // 71
    vcsNop2();
    vcsSta3(HMOVE);              // 76
}

// KERNEL_2: pairs 0 2 4 6 7 9 11 14 16, the morph, and the missile, enam 0 or 1
static inline void kernel2(const uint8_t *g, int enam) {
    vcsSta3(RESP0);                      // 3
    vcsWrite3(GRP0, g[0]);               // 6
    vcsWrite3(ENAM0 + enam, g[BIT0_36]); // 9: the missile pixel
    vcsNop2();
    vcsWrite3(GRP1, g[7]);               // 14
    vcsWrite3(ENABL, 0);                 // 17
    vcsJmp3();
    vcsWrite3(HMBL, LEFT74_4);           // 23: back, after a row's fine move (endRowA36)
    vcsNop2();
    vcsWrite3(GRP0, g[MORPH36]);         // 28: written while pair 0 still draws
    vcsSta3(RESP0);                      // 31
    vcsWrite3(GRP0, g[2]);               // 34
    vcsWrite3(GRP0, g[4]);               // 37
    vcsNop2();
    vcsWrite3(GRP0, g[6]);               // 42
    vcsNop2n(2);
    vcsWrite3(GRP1, g[9]);               // 49
    vcsNop2();
    vcsWrite3(GRP1, g[11]);              // 54
    vcsSta3(RESP0);                      // 57
    vcsWrite3(GRP0, g[14]);              // 60
    vcsSta3(RESP0);                      // 63
    vcsNop2();
    vcsWrite3(GRP0, g[16]);              // 68
    vcsWrite3(ENAM0 + enam, 0);          // 71: the missile off before its copies
    vcsNop2();
    vcsWrite3(HMP1, RIGHT_8);            // 76
}

// A row's 12 lines. Row type A starts with KERNEL_1, B with KERNEL_2.
static void drawRow36(const uint8_t (*row)[LINE36], bool a, uint8_t text) {
    for (int line = 0; line < FONT_HEIGHT; line += 4) {
        if (a) {
            kernel1(row[line], text);
            kernel2(row[line + 1], 1);
            kernel1(row[line + 2], text);
            kernel2(row[line + 3], 0);
        } else {
            kernel2(row[line], 1);
            kernel1(row[line + 1], text);
            kernel2(row[line + 2], 0);
            kernel1(row[line + 3], text);
        }
    }
}
static_assert(FONT_HEIGHT % 4 == 0, "rows are drawn four lines at a time");

// A line built at run time: stores and strobes by the cycle each completes on
struct Op36 {
    uint8_t c, reg, val, strobe;
};

// whether ops (in cycle order) fit a line: no overlap, no 1-cycle gap
static bool fits36(const Op36 *ops, int n) {
    int cyc = 0;
    for (int i = 0; i < n; i++) {
        int gap = ops[i].c - 3 - cyc;
        if (gap < 0 || gap == 1)
            return false;
        cyc = ops[i].c;
    }
    return 76 - cyc != 1;
}

static void emit36(const Op36 *ops, int n) {
    int cyc = 0;
    for (int i = 0; i < n; i++) {
        sleep36(ops[i].c - 3 - cyc);
        if (ops[i].strobe)
            vcsSta3(ops[i].reg);
        else
            vcsWrite3(ops[i].reg, ops[i].val);
        cyc = ops[i].c;
    }
    sleep36(76 - cyc);
}

// insert op into ops[0..n) in cycle order
static int insert36(Op36 *ops, int n, Op36 op) {
    int i = n;
    for (; i > 0 && ops[i - 1].c > op.c; i--)
        ops[i] = ops[i - 1];
    ops[i] = op;
    return n + 1;
}

// The ball: a RESBL strobe completing on stream cycle s puts it at screen
// pixel 3s - BALL_BASE36 (measured, COVER_TEST 4). An early HMOVE moves it
// HM pixels left (HMBL as -8..7), a late one (cycle 74) HM + 8. Layout pixel
// x is screen pixel x + 7, and the ball must sit there in KERNEL_1 lines,
// whose early HMOVE has moved it 4 right of where it is in KERNEL_2 lines.
#define BALL_BASE36 70
// The ball's screen pixel for a row (23, 39 or 55; 23 when the row has none).
// For these the strobe in endRowA36 and endRowB36 always lands between
// cycles 29 and 45, in their free stretch, so both always find a plan.
static inline int ballScreen36(int row) {
    return (rowBall36[row] < 0 ? BALL_FROM36 : rowBall36[row]) + 7;
}

// The line after a type A row (whose last line is KERNEL_2): sprites off, the
// next row's colours, the ball parked for it, and what KERNEL_1 would have
// done for the B row's first line (HMP1, and the late HMOVE). That HMOVE also
// moves the ball L = 0 to 15 left (HMBL L - 8); the B row's first line puts
// HMBL back after it. The original spends two lines here; one does.
static void endRowA36(int x, uint8_t back, uint8_t text) {
    static Op36 ops[12];
    for (int left = 0; left < 16; left++) {
        int p = x - 4 + left; // in KERNEL_2 lines, before the move
        if ((p + BALL_BASE36) % 3)
            continue;
        int s = (p + BALL_BASE36) / 3;
        int n = 0;
        ops[n++] = {3, RESP0, 0, 1};
        ops[n++] = {6, HMOVE, 0, 1};
        ops[n++] = {9, GRP0, 0, 0};
        ops[n++] = {12, GRP1, 0, 0};
        ops[n++] = {15, COLUBK, back, 0};
        ops[n++] = {18, COLUP0, text, 0};
        ops[n++] = {21, COLUP1, text, 0};
        ops[n++] = {63, HMP1, LEFT74_8, 0};
        ops[n++] = {66, HMBL, (uint8_t)(((left - 8) & 15) << 4), 0};
        ops[n++] = {76, HMOVE, 0, 1};
        n = insert36(ops, n, {(uint8_t)s, RESBL, 0, 1});
        if (s >= 24 && fits36(ops, n)) {
            emit36(ops, n);
            return;
        }
    }
}

// The line after a type B row (whose last line is KERNEL_1): sprites and
// ball off, the next row's colours, HMP1 for its first line, and the ball
// parked for it. The A row's first line's early HMOVE moves the ball h = -8
// to 4 left (HMBL h), and that line puts HMBL back at cycle 22, while the
// HMOVE is still moving things: 12 of its 15 steps are done, so only moves
// that need more than 12 (h above 4) would be cut short.
static void endRowB36(int x, uint8_t back, uint8_t text) {
    static Op36 ops[12];
    for (int h = -8; h <= 4; h++) {
        int p = x + h;
        if ((p + BALL_BASE36) % 3)
            continue;
        int s = (p + BALL_BASE36) / 3;
        int n = 0;
        ops[n++] = {3, RESP0, 0, 1};
        ops[n++] = {6, GRP0, 0, 0};
        ops[n++] = {9, GRP1, 0, 0};
        ops[n++] = {12, ENABL, 0, 0};
        ops[n++] = {15, COLUBK, back, 0};
        ops[n++] = {18, COLUP0, text, 0};
        ops[n++] = {21, COLUP1, text, 0};
        ops[n++] = {66, HMBL, (uint8_t)((h & 15) << 4), 0};
        ops[n++] = {69, HMP1, RIGHT_8, 0};
        n = insert36(ops, n, {(uint8_t)s, RESBL, 0, 1});
        if (s >= 24 && fits36(ops, n)) {
            emit36(ops, n);
            return;
        }
    }
}

// position an object: a strobe and a fine move for line 6's HMOVE (tiamat's
// positioningTiaElement), from the start of a line
static void position36(uint8_t res, uint8_t hm, int x) {
    vcsNop2n(2);
    for (; x >= 15; x -= 15) {
        vcsNop2();
        vcsJmp3();
    }
    vcsLda2((((x - 15) ^ 7) << 4) & 0xF0);
    vcsSta3(hm);
    vcsJmp3();
    vcsNop2n(4);
    vcsSta3(res);
}

#define PAD_TOP36 4
#define PAD_BOTTOM36 (SCREEN_Y - 3 - PAD_TOP36 - 1 - TEXT_ROWS * ROW_LINES)
static_assert(PAD_BOTTOM36 >= 0, "too many text rows for the screen");

void textKernel(bool marquee) {

    marqueeOn = marquee;

    if (scrollShown < 0) { // just set: packed in the next overblank
        blankFrame();
        return;
    }

    uint8_t headerCol, headerTextCol; // the header row's style; each body row has its own (rowColours)
    rowColours(0, &headerCol, &headerTextCol);

    // even frames start each row with type A, odd with B
    bool even = (textFrame++ & 1) == 0;

    vcsEndOverblank();
    palPad();
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);

    // line 1: three copies of each player and missile, an 8-pixel black
    // border each side (over the HMOVE combs), everything else off
    vcsWrite5(NUSIZ0, 3);
    vcsWrite5(NUSIZ1, 3);
    vcsWrite5(CTRLPF, 0x05); // reflected, playfield over the players, a 1-pixel ball
    vcsWrite5(PF0, 0x30);
    vcsWrite5(PF1, 0);
    vcsWrite5(PF2, 0);
    vcsWrite5(COLUPF, 0);
    vcsWrite5(GRP0, 0);
    vcsWrite5(GRP1, 0);
    vcsWrite5(ENAM0, 0);
    vcsWrite5(ENAM1, 0);
    vcsWrite5(ENABL, 0);
    vcsSta3(WSYNC);

    // lines 2-4: P1 at 64, the missiles at 143 (147 on odd frames, where the
    // first row's extra HMOVE moves them 4 left)
    position36(RESPONE, HMP1, 64);
    vcsWrite5(VDELP0, 0);
    vcsWrite5(VDELP1, 0);
    vcsWrite5(REFP0, 0);
    vcsWrite5(REFP1, 0);
    vcsSta3(WSYNC);
    position36(RESM0, HMM0, even ? 143 : 147);
    vcsSta3(WSYNC);
    position36(RESM1, HMM1, even ? 143 : 147);
    vcsSta3(WSYNC);

    // line 5: the ball for the header row, in KERNEL_2 lines 4 left of where
    // KERNEL_1 lines show it; on odd frames the line before the header row
    // moves it 4 left too. Line 6's HMOVE moves it h left.
    {
        int target = ballScreen36(0) - 4 + (even ? 0 : 4);
        int h = -8, s = 0;
        for (; h <= 7; h++) {
            int p = target + h;
            s = (p + BALL_BASE36) / 3;
            if ((p + BALL_BASE36) % 3 == 0 && s - 2 - 8 >= 2)
                break;
        }
        vcsWrite5(HMBL, (uint8_t)((h & 15) << 4)); // 5
        sleep36(s - 2 - 3 - 5);                     // stream cycle s is line cycle s - 2
        vcsSta3(RESBL);
        vcsSta3(WSYNC);
    }

    // line 6: the fine moves, the header's colours, the kernel's motion, and
    // A, X and Y loaded with the bus-stuffing masks, which nothing after this
    // may change (on hardware vcsWrite3 takes the bits it cannot stuff from them)
    vcsSta3(HMOVE);
    vcsLda2(headerTextCol);
    vcsSta3(COLUP0);
    vcsSta3(COLUP1);
    vcsWrite5(COLUBK, headerCol);
    vcsWrite5(VBLANK, 0);
    vcsWrite5(HMP0, LEFT74_14);
    vcsLda2(LEFT74_4); // and right 4 at the start of a line: no net motion
    vcsSta3(HMM0);
    vcsSta3(HMM1);
    vcsSta3(HMBL);
    vcsWrite5(HMP1, RIGHT_8);
    vcsLdaForBusStuff2();
    vcsLdxForBusStuff2();
    vcsLdyForBusStuff2();
    vcsSta3(WSYNC);

    for (int i = 0; i < PAD_TOP36; i++)
        vcsSta3(WSYNC);

    // the line before the header: a B row needs KERNEL_1's last HMOVE
    if (even)
        sleep36(74);
    else {
        sleep36(71);
        vcsSta3(HMOVE); // 74
    }
    // from here each line's stream starts at cycle 74 of the line before: its
    // first strobe completes at cycle 1

    for (int r = 0; r < TEXT_ROWS; r++) {
        bool a = (r & 1) == !even;
        uint8_t back, text, nextBack, nextText;
        rowColours(r, &back, &text);
        drawRow36(rows36[r], a, text);
        if (r + 1 < TEXT_ROWS) {
            rowColours(r + 1, &nextBack, &nextText);
            if (a)
                endRowA36(ballScreen36(r + 1), nextBack, nextText);
            else
                endRowB36(ballScreen36(r + 1), nextBack, nextText);
        } else {
            vcsSta3(RESP0);
            vcsWrite3(GRP0, 0);
            vcsWrite3(GRP1, 0);
            vcsWrite3(ENABL, 0);
            vcsSta3(WSYNC);
        }
    }

    for (int i = 0; i < PAD_BOTTOM36; i++)
        vcsSta3(WSYNC);

    vcsWrite5(VBLANK, 2);
    palPad();

    swcha_prev = swcha;
    inpt4_prev = inpt4;
    swcha = vcsRead4(SWCHA);
    vcsNop2();
    inpt4 = vcsRead4(INPT4);
    vcsNop2();
    swchb_prev = swchb;
    swchb = vcsRead4(SWCHB);
    vcsNop2();

#ifdef TEXTKERNEL_FRAME_HOOK
    TEXTKERNEL_FRAME_HOOK(); // the program's own end-of-frame work, while the 6507 still runs the stream
#endif
    vcsStartOverblank();
}

#else // TEXT_COLUMNS == 32

// The two scanline patterns, PlusCart's _KERNEL_A and _KERNEL_B with every
// sprite store a 3-cycle bus-stuffed write (vcsWrite3: Y holds $FF) completing
// on the same cycle as the original's. The cycles that frees carry the
// missile's enable writes. "@c" is the cycle a store completes on.

// Pattern A. Enters at cycle 14, ends with the RESP0 strobe that completes at
// cycle 0 of the next line. M0's copies draw at screen 104 (clock 172), 120
// and 136: each enable write lands between the copy before and its own.
static inline void lineA(const uint8_t *g) {
    vcsNop2n(2);
    vcsWrite3(GRP1, g[4]);          // @21
    vcsNop2();
    vcsWrite3(GRP0, g[0]);          // @26
    vcsWrite3(ENAM0, g[PAIRS + 0]); // @29 for screen 104
    vcsWrite3(GRP0, g[2]);          // @32
    vcsWrite3(HMM0, 0x80);          // @35 as HMP1: the B line's early HMOVE cancels its late one
    vcsJmp3();
    vcsWrite3(GRP1, g[6]);          // @41
    vcsJmp3();
    vcsWrite3(GRP1, g[8]);          // @47
    vcsSta3(RESP0);                 // @50
    vcsWrite3(GRP0, g[11]);         // @53
    vcsSta3(RESP0);                 // @56 6 after the last: the main copy at 105
    vcsWrite3(ENAM0, g[PAIRS + 1]); // @59 after 104, before 120
    vcsWrite3(GRP0, g[13]);         // @62 after the 105 copy, before 121
    vcsWrite3(ENAM0, g[PAIRS + 2]); // @65 after 120, before 136
    vcsWrite3(GRP0, g[15]);         // @68 after the 121 copy, before 137
    vcsWrite3(HMP1, 0x80);          // @71
    vcsNop2();
    vcsSta3(RESP0);                 // @00
}

// Pattern B. Enters at cycle 16, ends with HMOVE at cycle 73 and a RESP0
// strobe that completes at cycle 1 of the next line. The missile is off.
static inline void lineB(const uint8_t *g) {
    vcsNop2n(2);
    vcsWrite3(GRP1, g[5]);  // @23
    vcsNop2n(2);
    vcsWrite3(GRP0, g[1]);  // @30
    vcsNop2();
    vcsWrite3(GRP0, g[3]);  // @35
    vcsWrite3(ENAM0, 0);    // @38
    vcsWrite3(GRP0, g[10]); // @41
    vcsWrite3(GRP1, g[7]);  // @44
    vcsSta3(RESP0);         // @47
    vcsWrite3(GRP1, g[9]);  // @50
    vcsSta3(RESP0);         // @53
    vcsWrite3(HMM0, 0);     // @56 before the late HMOVE, as HMP1
    vcsWrite3(GRP0, g[12]); // @59
    vcsNop2();
    vcsWrite3(GRP0, g[14]); // @64
    vcsNop2();
    vcsWrite3(HMP1, 0);     // @69
    vcsSta4(HMOVE);         // @73
    vcsSta4(RESP0);         // @01
}

// A row of text: 12 glyph lines, cycle exact from cycle 0 of the first, then
// the sprites and missile cleared and a WSYNC to end the blank 13th line
// ... and, unless it is the last, the next row's colours (rowColours) at the
// start of that 13th line, so the line is in the next row's colour
static void drawRow(const uint8_t (*row)[ROW32], bool startWithA, int nextRow) {
    for (int line = 0; line < FONT_HEIGHT; line++) {
        bool a = ((line & 1) == 0) == startWithA;
        if (a) {
            if (line == 0)
                vcsNop2n(7); // SLEEP 14 from cycle 0
            else {
                vcsJmp3(); // SLEEP 13 from cycle 1
                vcsNop2n(5);
            }
            lineA(row[line]);
        } else {
            vcsSta3(HMOVE); // @03
            vcsSta3(RESP0); // @06
            vcsNop2n(5);    // SLEEP 10
            lineB(row[line]);
        }
    }
    vcsWrite3(GRP0, 0);
    vcsWrite3(GRP1, 0);
    vcsWrite3(ENAM0, 0);
    if (nextRow < TEXT_ROWS) {
        uint8_t back, text;
        rowColours(nextRow, &back, &text);
        vcsWrite3(COLUBK, back); // 12
        vcsWrite3(COLUP0, text); // 15
        vcsWrite3(COLUP1, text); // 18
    }
    vcsSta3(WSYNC);
}

void textKernel(bool marquee) {

    marqueeOn = marquee;

    if (scrollShown < 0) { // just set: packed in the next overblank
        blankFrame();
        return;
    }

    uint8_t headerCol, headerTextCol; // the header row's style; each body row has its own (rowColours)
    rowColours(0, &headerCol, &headerTextCol);

    // even frames start each row with pattern A and P0 at x = 0; odd frames
    // with pattern B and P0 at x = 3, which the B line's first HMOVE moves to 8
    bool even = (textFrame++ & 1) == 0;

    vcsEndOverblank();
    palPad();
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);

    // position P0 (RESP0 completing at cycle 23 puts it at 6) and P1 (cycle
    // 38, 51), then the fine moves to bring them to 0 or 3, and 48
    vcsWrite5(NUSIZ0, 3);
    vcsWrite5(NUSIZ1, 3);
    vcsWrite5(CTRLPF, 0x31);
    vcsWrite5(PF0, 0x70); // mask 12 pixels at each side
    vcsSta3(RESP0);       // @23
    vcsNop2n(6);
    vcsSta3(RESPONE);     // @38
    vcsWrite5(HMP0, even ? 0x60 : 0x30);
    vcsWrite5(HMP1, 0x30);
    vcsWrite5(PF1, 0);  // @53
    vcsSta3(RESM0);     // @56: M0 at screen 104 (a missile is a pixel left of a player)
    vcsWrite5(PF2, 0);
    vcsWrite5(COLUPF, 0);
    vcsWrite5(HMM0, 0); // @71: line 2's HMOVE leaves M0 where it is
    vcsSta3(WSYNC);

    vcsSta3(HMOVE);
    vcsWrite5(REFP0, 0);
    vcsWrite5(REFP1, 0);
    vcsWrite5(GRP0, 0);
    vcsWrite5(GRP1, 0);
    vcsWrite5(COLUBK, headerCol);
    vcsWrite5(COLUP0, headerTextCol);
    vcsWrite5(COLUP1, headerTextCol);
    vcsWrite5(VDELP0, 0);
    vcsWrite5(VDELP1, 0);
    vcsWrite5(ENAM0, 0);
    // A, X and Y hold the bus-stuffing masks from here: on hardware
    // vcsWrite3 takes the bits it cannot stuff from them, so nothing after
    // this may change them (5-cycle writes are a NOP and a vcsWrite3, not
    // vcsWrite5, whose LDA would clobber A)
    vcsLdaForBusStuff2();
    vcsLdxForBusStuff2();
    vcsLdyForBusStuff2();
    vcsSta3(WSYNC);

    vcsSta3(HMCLR);
    vcsNop2(); vcsWrite3(HMP0, 0xC0);
    vcsNop2(); vcsWrite3(HMP1, 0x80);
    vcsNop2(); vcsWrite3(HMM0, 0x80); // with HMP1, for a first B line
    vcsNop2n(23);
    vcsJmp3();
    vcsNop2(); vcsWrite3(VBLANK, 0); // @72: the rest of this line is under the right mask
    vcsSta3(WSYNC);

    for (int i = 0; i < PAD_TOP; i++)
        vcsSta3(WSYNC);

    drawRow(rows32[0], even, TEXT_ROWS); // the header keeps its colours through its 13th line

    uint8_t backCol, textCol; // the gap under the header takes the first body row's
    rowColours(1, &backCol, &textCol);
    vcsNop2(); vcsWrite3(COLUBK, backCol);
    vcsNop2(); vcsWrite3(COLUP0, textCol);
    vcsNop2(); vcsWrite3(COLUP1, textCol);
    for (int i = 0; i < HEADER_GAP; i++)
        vcsSta3(WSYNC);

    for (int r = 1; r < TEXT_ROWS; r++)
        drawRow(rows32[r], even, r + 1);

    for (int i = 0; i < PAD_BOTTOM; i++)
        vcsSta3(WSYNC);

    vcsWrite5(VBLANK, 2);
    palPad();

    swcha_prev = swcha;
    inpt4_prev = inpt4;
    swcha = vcsRead4(SWCHA);
    vcsNop2();
    inpt4 = vcsRead4(INPT4);
    vcsNop2();
    swchb_prev = swchb;
    swchb = vcsRead4(SWCHB);
    vcsNop2();

#ifdef TEXTKERNEL_FRAME_HOOK
    TEXTKERNEL_FRAME_HOOK(); // the program's own end-of-frame work, while the 6507 still runs the stream
#endif
    vcsStartOverblank();
}
#endif

// EOF
