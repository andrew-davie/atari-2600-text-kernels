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
// the 6507's instruction stream through vcsLib. Two kernels, chosen by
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

// PlusCart menu colours
enum {
    NTSC_BACK = 0x92,
    NTSC_TEXT = 0x08,
    NTSC_HEADER = 0x90,
    NTSC_HEADER_TEXT = 0x0A,

    PAL_BACK = 0xD2,
    PAL_TEXT = 0x0A,
    PAL_HEADER = 0xB0,
    PAL_HEADER_TEXT = 0x0A,

    // the background of a highlighted line (textHighlight)
    NTSC_HIGHLIGHT = 0x96,
    PAL_HIGHLIGHT = 0xD6,
};

// the body line drawn on the highlight colour (-1: none), and each line's
// own background (TEXT_BACK_...)
static int highlightLine = -1;
static uint16_t lineBack[TEXT_MAX_LINES];

void textHighlight(int line) { highlightLine = line; }

// one body line drawn in its own text colour (-1: none)
static int colouredLine = -1;
static uint8_t colouredText;

void textLineColour(int line, uint8_t colour) {
    colouredLine = line;
    colouredText = colour;
}

// the footer: the last screen row, fixed while the body scrolls above it
static char footerLine[TEXT_LINE_MAX + 1];
static bool hasFooter = false;
static uint8_t footerBack, footerText;

void textLineBack(int line, int back) {
    if (line >= 0 && line < TEXT_MAX_LINES)
        lineBack[line] = (uint16_t)back;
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
#define lines(i) (textBuf + lineStart[i])
static char headerLine[TEXT_LINE_MAX + 1];
static bool headerFixed;
static int lineCount = 0;
static int scroll = 0;       // first body line on screen
static int scrollShown = -1; // scroll the rows were packed for

static int textFrame = 0;

// body rows on screen: all but the header, and the footer if there is one
static inline int bodyRows() { return TEXT_BODY_ROWS - (hasFooter ? 1 : 0); }

void textFooter(const char *text, uint8_t back, uint8_t colour) {
    int len = 0;
    while (text && text[len] && len < TEXT_LINE_MAX) {
        footerLine[len] = text[len];
        len++;
    }
    footerLine[len] = 0;
    hasFooter = len > 0;
    footerBack = back;
    footerText = colour;
    scrollShown = -1; // the rows repacked
}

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

// Lay out n characters (or a whole string, n < 0) from the pen: each one's x
// (if wanted), the right edge of the last glyph in *end, and the pen after
// it is returned. A glyph's advance looks at the character after it (the
// string goes on past n). Careful with loops that scan to a string's end:
// GCC turns a bare one into a call to strlen, which the firmware does not
// provide (the ARM faults, and the mock build can't tell).
static int layoutFrom(int pen, const char *s, int n, uint8_t *x, int *end, bool fixed);

static inline bool placing(char c) { return c == TEXT_MARK_AT || c == TEXT_MARK_RIGHT; }

// how wide a run of text is (to the next placing marker, break, tab or the end)
static int runWidth(const char *s, bool fixed) {
    int k = 0;
    while (k < TEXT_LINE_MAX && s[k] && !placing(s[k]) && s[k] != TEXT_BREAK[0] && s[k] != '\t' && s[k] != '\n')
        k++;
    int end = 0;
    layoutFrom(0, s, k, 0, &end, fixed);
    return end;
}

static int layoutFrom(int pen, const char *s, int n, uint8_t *x, int *end, bool fixed) {
    int e = pen;
    for (int i = 0; i != n && s[i]; i++) {
        int px;
        if (placing(s[i])) { // the pen jumps: the run starts (or ends) at a pixel
            int at = (uint8_t)s[i + 1] & 0x7F;
            if (s[i] == TEXT_MARK_RIGHT)
                at -= runWidth(s + i + 2, fixed);
            pen = e = px = at < 0 ? 0 : at;
        } else if ((uint8_t)s[i] & 0x80) { // a placing marker's pixel: no width
            px = e = pen;
        } else if (fixed) {
            px = pen + FIXED_INSET;
            e = px + FIXED_WIDTH;
            pen += FIXED_CELL;
        } else {
            const Glyph *g = glyph(s[i]);
            // a Y's arms leave room: it tucks a column in at each side
            // (starting a pixel left, unless it's at the start of the line,
            // and with no gap after it)
            bool y = s[i] == 'Y';
            if (y && pen > 0)
                pen--;
            px = pen;
            e = px + g->width;
            pen = e + ((g->flags & FONT_NOSPACE) || y ? 0 : FONT_GAP);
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

static int layoutLine(const char *text, bool fixed) {
    int n = 0, pen = 0;
    for (; text[n]; n++) {
        if (text[n] == '\t') {
            int end;
            layoutFrom(pen, text + n + 1, -1, 0, &end, fixed);
            int start = pen + (TEXT_PIXELS - end);
            if (start < pen)
                start = pen;
            penX[n] = (uint8_t)pen;
            pen = start;
            continue;
        }
        pen = layoutFrom(pen, text + n, 1, penX + n, 0, fixed);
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
    lineCount++;
    char *dst = textBuf + textUsed;
    for (int i = 0; i < used; i++)
        dst[i] = line[i];
    dst[used] = 0;
    textUsed += used + 1;
}

void textSet(const char *header, const char *body, int mode) {

    int len = 0;
    while (header[len] && len < TEXT_LINE_MAX) {
        headerLine[len] = header[len];
        len++;
    }
    headerLine[len] = 0;
    bool fixed = mode == TEXT_FIXED || !TEXT_PROPORTIONAL_OK;
    headerFixed = fixed;

    // word wrap: fill each line with as many whole words as fit its pixels,
    // breaking a word only if it is longer than a line

    lineCount = 0;
    textUsed = 0;
    static char line[TEXT_LINE_MAX + 1];
    int used = 0; // characters on the line
    int pen = 0; // where the next glyph goes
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
            indent = 0;
            if (lineCount < TEXT_MAX_LINES && p[1])
                storeLine("", 0, fixed);
            p++;
            continue;
        }

        if (*p == TEXT_BREAK[0]) {
            // end of line, no blank line after it
            storeLine(line, used, fixed);
            used = 0;
            pen = 0;
            indent = 0;
            p++;
            if (lineCount >= TEXT_MAX_LINES)
                break;
            continue;
        }

        if (*p == TEXT_MARK_PROPORTIONAL[0] || *p == TEXT_MARK_FIXED[0]) {
            // a change of layout: from the next line on
            if (used)
                storeLine(line, used, fixed);
            used = 0;
            fixed = *p == TEXT_MARK_FIXED[0] || !TEXT_PROPORTIONAL_OK;
            pen = 0;
            indent = 0;
            p++;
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
        while (w[wlen] && w[wlen] != ' ' && w[wlen] != '\t' && w[wlen] != '\n' && w[wlen] != TEXT_BREAK[0] &&
               w[wlen] != TEXT_MARK_PROPORTIONAL[0] && w[wlen] != TEXT_MARK_FIXED[0])
            wlen++;

        if (indent < 0) { // a word gap, or a new line if the word does not fit
            int end;
            layoutFrom(layoutFrom(pen, " ", 1, 0, 0, fixed), w, wlen, 0, &end, fixed);
            if (end > TEXT_PIXELS || used + 1 + wlen > TEXT_LINE_MAX) {
                storeLine(line, used, fixed);
                used = 0;
                pen = 0;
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
    highlightLine = -1;
    colouredLine = -1;
    hasFooter = false;
    for (int i = 0; i < TEXT_MAX_LINES; i++)
        lineBack[i] = TEXT_BACK_NORMAL;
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
#define ROW_BYTES 20
typedef uint8_t RowBits[FONT_HEIGHT + 1][ROW_BYTES];

static void rowBits(const char *text, bool fixed, RowBits bits) {
    for (int line = 0; line <= FONT_HEIGHT; line++)
        for (int i = 0; i < ROW_BYTES; i++)
            bits[line][i] = 0;
    int n = layoutLine(text, fixed);
    for (int c = 0; c < n; c++) {
        if (text[c] == '\t' || text[c] == ' ' || (uint8_t)text[c] < ' ' || (uint8_t)text[c] & 0x80)
            continue; // nothing to draw: spaces, markers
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

static inline uint8_t window(const uint8_t *bits, int x) {
    if (x < 0 || x >= 160)
        return 0;
    unsigned w = bits[x >> 3] << 8;
    if ((x >> 3) + 1 < ROW_BYTES)
        w |= bits[(x >> 3) + 1];
    return (uint8_t)(w >> (8 - (x & 7)));
}

// the text of screen row r (0 is the header) and its layout
static const char *rowText(int r, bool *fixed) {
    if (r == 0) {
        *fixed = headerFixed;
        return headerLine;
    }
    if (hasFooter && r == TEXT_ROWS - 1) {
        *fixed = headerFixed;
        return footerLine;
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

static void packScreen() {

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

    for (int r = 0; r < TEXT_ROWS; r++) {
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

#else // !TEXT_WIDE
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

static void packScreen() {
    static RowBits bits;
    for (int r = 0; r < TEXT_ROWS; r++) {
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

void textUpdate() {

    static int held = 0;

    int maxScroll = lineCount - bodyRows();
    if (maxScroll < 0)
        maxScroll = 0;

    int step = 0;
    if (Joy0_Up)
        step = -1;
    else if (Joy0_Down)
        step = 1;
    else if (Joy0_Left)
        step = -bodyRows();
    else if (Joy0_Right)
        step = bodyRows();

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

    if (scroll != scrollShown)
        packScreen();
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

static void clearLine40() {
    vcsWrite3(GRP0, 0);  // 3
    vcsWrite3(GRP1, 0);  // 6
    vcsWrite3(ENABL, 0); // 9
    vcsJmp3();           // 12
    vcsNop2n(32);        // 76
}

void textKernel() {

    if (scrollShown < 0)
        packScreen();

    bool ntsc = activeSystem == SYSTEM_NTSC;
    uint8_t backCol = ntsc ? NTSC_BACK : PAL_BACK;
    uint8_t textCol = ntsc ? NTSC_TEXT : PAL_TEXT;
    uint8_t headerCol = ntsc ? NTSC_HEADER : PAL_HEADER;
    uint8_t headerTextCol = ntsc ? NTSC_HEADER_TEXT : PAL_HEADER_TEXT;

    int parity = textFrame & 1; // which template this frame draws with
    if (BALL_FILL40)
        selectBalls(TEMPLATE_INDEX(0, parity), textFrame >> 1);
    textFrame++;

    vcsEndOverblank();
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
    else
        handOverLine40(0, parity);

    for (int r = 1; r < TEXT_ROWS; r++) {
        drawRow40(r, parity);
        if (r + 1 < TEXT_ROWS && BALL_FILL40)
            ballLine40(r + 1, parity);
        else
            handOverLine40(r, parity);
    }

    for (int i = 0; i < PAD_BOTTOM; i++)
        clearLine40();

    vcsWrite5(VBLANK, 2);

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

#else // !TEXT_WIDE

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
// back, text: the background and text colours from the blank line on - the
// row below's (its blank line is the one above it)
static void drawRow(const uint8_t (*row)[ROW32], bool startWithA, uint8_t back, uint8_t text) {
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
    vcsWrite3(COLUBK, back); // ~cycle 12: still in the horizontal blank, so the whole line
    vcsWrite3(COLUP0, text);  // (nothing is drawn on this line: any time will do)
    vcsWrite3(COLUP1, text);
    vcsSta3(WSYNC);
}

// each screen row's background and text colours (row 0, the header)
static void screenColours(uint8_t *rowBack, uint8_t *rowText) {
    bool ntsc = activeSystem == SYSTEM_NTSC;
    uint8_t backCol = ntsc ? NTSC_BACK : PAL_BACK;
    uint8_t textCol = ntsc ? NTSC_TEXT : PAL_TEXT;
    uint8_t headerCol = ntsc ? NTSC_HEADER : PAL_HEADER;
    uint8_t highlightCol = ntsc ? NTSC_HIGHLIGHT : PAL_HIGHLIGHT;
    rowBack[0] = headerCol;
    rowText[0] = ntsc ? NTSC_HEADER_TEXT : PAL_HEADER_TEXT;
    // each body row's background (screen row r is body line scroll + r - 1)
    for (int r = 1; r <= TEXT_ROWS; r++) {
        int line = scroll + r - 1;
        rowText[r] = r < TEXT_ROWS && line == colouredLine ? colouredText : textCol;
        int back = r < TEXT_ROWS && line < TEXT_MAX_LINES ? lineBack[line] : TEXT_BACK_NORMAL;
        if (r < TEXT_ROWS && line == highlightLine)
            back = TEXT_BACK_HIGHLIGHT;
        rowBack[r] = back & TEXT_BACK_COLOUR ? (uint8_t)back
                   : back == TEXT_BACK_HIGHLIGHT ? highlightCol : back == TEXT_BACK_HEADER ? headerCol : backCol;
    }
    if (hasFooter) {
        rowBack[TEXT_ROWS - 1] = footerBack;
        rowText[TEXT_ROWS - 1] = footerText;
    }
}

void textKernel() {

    if (scrollShown < 0)
        packScreen();

    uint8_t rowBack[TEXT_ROWS + 1], rowText[TEXT_ROWS + 1];
    screenColours(rowBack, rowText);
    bool ntsc = activeSystem == SYSTEM_NTSC;
    uint8_t backCol = ntsc ? NTSC_BACK : PAL_BACK, textCol = ntsc ? NTSC_TEXT : PAL_TEXT;
    uint8_t headerCol = rowBack[0], headerTextCol = rowText[0];

    // even frames start each row with pattern A and P0 at x = 0; odd frames
    // with pattern B and P0 at x = 3, which the B line's first HMOVE moves to 8
    bool even = (textFrame++ & 1) == 0;

    vcsEndOverblank();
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

    drawRow(rows32[0], even, headerCol, headerTextCol);

    vcsNop2(); vcsWrite3(COLUBK, backCol);
    vcsNop2(); vcsWrite3(COLUP0, textCol);
    vcsNop2(); vcsWrite3(COLUP1, textCol);
    for (int i = 0; i < HEADER_GAP - 1; i++)
        vcsSta3(WSYNC);
    // the last line of the gap in the first row's colour, as each row's blank line above it
    vcsNop2(); vcsWrite3(COLUBK, rowBack[1]);
    vcsNop2(); vcsWrite3(COLUP0, rowText[1]);
    vcsNop2(); vcsWrite3(COLUP1, rowText[1]);
    vcsSta3(WSYNC);

    for (int r = 1; r < TEXT_ROWS; r++)
        drawRow(rows32[r], even, rowBack[r + 1], rowText[r + 1]);

    for (int i = 0; i < PAD_BOTTOM; i++)
        vcsSta3(WSYNC);

    vcsWrite5(VBLANK, 2);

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
// ---------------------------------------------------------------------------
// A bitmap in a text screen (ported from ChessElf's text kernel)

static_assert(TEXT_BITMAP_BYTES == ROW32, "a bitmap line is packed as a text row's line");

void textBitmapPack(const uint8_t *bits, uint8_t *out) {
    uint8_t line[ROW_BYTES] = {0}; // (window reads a byte past a pair's)
    for (int i = 0; i < 16; i++)
        line[i] = bits[i];
    for (int k = 0; k < MISSING; k++) {
        int x = MISSING_X + 16 * k;
        out[PAIRS + k] = (line[x >> 3] & (0x80 >> (x & 7))) ? 2 : 0;
    }
    for (int pair = 0; pair < PAIRS; pair++)
        out[pair] = window(line, pair * 8 + pairShift(pair)) & (pairShift(pair) ? 0xFE : 0xFF);
}

// The three set-up lines before a block of the kernel's lines (a bitmap, or
// a row drawn after one): VBLANK on, the sprites placed and sized as for the
// screen, the colours set, the bus-stuffing masks loaded, VBLANK off at the
// end of the third. Entered and left at cycle 0 of a line
static void blockSetup(bool even, uint8_t back, uint8_t text) {
    vcsWrite5(VBLANK, 2);
    vcsWrite5(CTRLPF, 0x31);
    vcsWrite5(PF0, 0x70); // mask 12 pixels at each side
    vcsNop2();
    vcsJmp3();
    vcsSta3(RESP0);       // @23
    vcsNop2n(6);
    vcsSta3(RESPONE);     // @38
    vcsWrite5(HMP0, even ? 0x60 : 0x30);
    vcsWrite5(HMP1, 0x30);
    vcsWrite5(PF1, 0);  // @53
    vcsSta3(RESM0);     // @56: M0 at screen 104
    vcsWrite5(PF2, 0);
    vcsWrite5(COLUPF, 0);
    vcsWrite5(HMM0, 0); // @71
    vcsSta3(WSYNC);

    vcsSta3(HMOVE);
    vcsWrite5(NUSIZ0, 3);
    vcsWrite5(NUSIZ1, 3);
    vcsWrite5(REFP0, 0);
    vcsWrite5(REFP1, 0);
    vcsWrite5(GRP0, 0);
    vcsWrite5(GRP1, 0);
    vcsWrite5(COLUBK, back);
    vcsWrite5(COLUP0, text);
    vcsWrite5(COLUP1, text);
    vcsWrite5(VDELP0, 0);
    vcsWrite5(VDELP1, 0);
    vcsWrite5(ENAM0, 0);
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
    vcsNop2(); vcsWrite3(VBLANK, 0); // @72
    vcsSta3(WSYNC);
}

#define BLOCK_SETUP_LINES 3

void textKernelBitmap(const uint8_t (*lines)[TEXT_BITMAP_BYTES], int count, uint8_t back, uint8_t ink, int rowsReplaced) {

    if (scrollShown < 0)
        packScreen();

    uint8_t rowBack[TEXT_ROWS + 1], rowText[TEXT_ROWS + 1];
    screenColours(rowBack, rowText);
    bool even = (textFrame++ & 1) == 0;

    // the lines it takes: as many as the screen's, the rest padding
    int firstRow = 1 + rowsReplaced;
    int used = PAD_TOP + ROW_LINES + HEADER_GAP + BLOCK_SETUP_LINES + count + 1 +
               (TEXT_ROWS - firstRow) * (BLOCK_SETUP_LINES + ROW_LINES);
    int pad = SCREEN_Y - used;
    if (pad < 0) { // (too much asked of it: the bitmap cut short)
        count += pad;
        pad = 0;
    }

    vcsEndOverblank();
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);
    vcsSta3(WSYNC);

    // the header row: set up as textKernel's
    vcsWrite5(NUSIZ0, 3);
    vcsWrite5(NUSIZ1, 3);
    vcsWrite5(CTRLPF, 0x31);
    vcsWrite5(PF0, 0x70);
    vcsSta3(RESP0);       // @23
    vcsNop2n(6);
    vcsSta3(RESPONE);     // @38
    vcsWrite5(HMP0, even ? 0x60 : 0x30);
    vcsWrite5(HMP1, 0x30);
    vcsWrite5(PF1, 0);  // @53
    vcsSta3(RESM0);     // @56
    vcsWrite5(PF2, 0);
    vcsWrite5(COLUPF, 0);
    vcsWrite5(HMM0, 0); // @71
    vcsSta3(WSYNC);

    vcsSta3(HMOVE);
    vcsWrite5(REFP0, 0);
    vcsWrite5(REFP1, 0);
    vcsWrite5(GRP0, 0);
    vcsWrite5(GRP1, 0);
    vcsWrite5(COLUBK, rowBack[0]);
    vcsWrite5(COLUP0, rowText[0]);
    vcsWrite5(COLUP1, rowText[0]);
    vcsWrite5(VDELP0, 0);
    vcsWrite5(VDELP1, 0);
    vcsWrite5(ENAM0, 0);
    vcsLdaForBusStuff2();
    vcsLdxForBusStuff2();
    vcsLdyForBusStuff2();
    vcsSta3(WSYNC);

    vcsSta3(HMCLR);
    vcsNop2(); vcsWrite3(HMP0, 0xC0);
    vcsNop2(); vcsWrite3(HMP1, 0x80);
    vcsNop2(); vcsWrite3(HMM0, 0x80);
    vcsNop2n(23);
    vcsJmp3();
    vcsNop2(); vcsWrite3(VBLANK, 0); // @72
    vcsSta3(WSYNC);

    for (int i = 0; i < PAD_TOP; i++)
        vcsSta3(WSYNC);

    drawRow(rows32[0], even, back, ink);
    for (int i = 0; i < HEADER_GAP; i++)
        vcsSta3(WSYNC);

    // the bitmap: its own set-up, its lines in turn A and B, a closing line
    blockSetup(even, back, ink);
    for (int line = 0; line < count; line++) {
        if (((line & 1) == 0) == even) {
            if (line == 0)
                vcsNop2n(7); // SLEEP 14 from cycle 0
            else {
                vcsJmp3(); // SLEEP 13 from cycle 1
                vcsNop2n(5);
            }
            lineA(lines[line]);
        } else {
            vcsSta3(HMOVE); // @03
            vcsSta3(RESP0); // @06
            vcsNop2n(5);    // SLEEP 10
            lineB(lines[line]);
        }
    }
    vcsWrite3(GRP0, 0);
    vcsWrite3(GRP1, 0);
    vcsWrite3(ENAM0, 0);
    vcsSta3(WSYNC);

    // the rows after it, each set up afresh
    for (int r = firstRow; r < TEXT_ROWS; r++) {
        blockSetup(even, rowBack[r], rowText[r]);
        drawRow(rows32[r], even, rowBack[r], rowText[r]);
    }

    vcsWrite5(VBLANK, 2); // (the padding blank)
    for (int i = 0; i < pad; i++)
        vcsSta3(WSYNC);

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
    TEXTKERNEL_FRAME_HOOK();
#endif
    vcsStartOverblank();
}
#endif

// EOF
