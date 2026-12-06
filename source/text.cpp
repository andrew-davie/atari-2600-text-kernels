#include "text.h"

#include "font.h"
#include "joystick.h"
#include "textdraw.h"

// A text screen drawn with the two player sprites by the ARM, which supplies
// the 6507's instruction stream through vcsLib. Two kernels, chosen by
// TEXT_WIDE in text.h:
//
// 32 columns (TEXT_WIDE 0, the default): the PlusCart menu kernel (PlusCart.asm
// and cartridge_firmware.c in https://github.com/Al-Nafuur/United-Carts-of-Atari).
// Both players show three close copies and P0 is re-strobed mid-line; two
// scanline patterns, A and B, each draw half the 16 eight-pixel character
// pairs, alternating down a row and swapping every frame, so each pixel is
// drawn on alternate frames across 128 pixels (screen 16-143). The original
// cannot draw three pixel columns; here missile 0 draws them (see the 32
// column packer and lineA), which the bus-stuffed stores make room for.
//
// 40 columns (TEXT_WIDE 1): each frame runs one generated scanline template
// (tools/gen40.py) for every glyph line, a cycle-counted stream of strobes and
// bus-stuffed stores drawing 10 sprite copies, each showing the 8 pixels of
// the row bitmap from its own position; the two frames' templates between
// them cover the 160 pixels, except 9 they never draw (gaps where copies do
// not quite meet), which fixed-width text keeps on its blank gap columns.
//
// Either way text is laid out in pixels, proportional (each glyph its own
// width, from font.txt) or fixed-width (4-pixel cells), chosen per text and
// switchable between paragraphs by a marker in the body.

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
};

// ---------------------------------------------------------------------------
// the text

// The wrapped body text, each line a string in one buffer (the ARM's RAM is
// tight: a 2D array at the longest possible line would not fit), with each
// line's layout
#ifndef TEXT_BUF_SIZE
#define TEXT_BUF_SIZE 5120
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

// ---------------------------------------------------------------------------
// metrics
//
// Text is measured in pixels from a pen. Proportional: a glyph goes at the
// pen, which moves on its width and then FONT_GAP, unless the glyph is
// flagged FONT_NOSPACE (punctuation that is followed by a space anyway).
// Fixed-width: FIXED_CELL pixels a character, the glyph FIXED_INSET in from
// the cell's left (the gap column first, as the PlusCart menu), using its
// narrow version if it has one and otherwise its left 3 columns.

#define MARGIN 1      // proportional: pixels before the first glyph and after the last
#define FIXED_CELL 4
#define FIXED_INSET 1
#define FIXED_WIDTH 3 // glyph columns in a cell

static inline const Glyph *glyph(char c) {
    if (c < FONT_FIRST || c > FONT_LAST)
        c = ' ';
    return &font[c - FONT_FIRST];
}

// the art to draw for a character: fixed-width text prefers the narrow version
static inline const Glyph *glyphArt(char c, bool fixed) {
    const Glyph *g = glyph(c);
    if (fixed && g->narrow)
        g = &fontNarrow[g->narrow - 1];
    return g;
}

static inline int lineMargin(bool fixed) { return fixed ? 0 : MARGIN; }

// Lay out n characters (or a whole string, n < 0) from the pen: each one's x
// (if wanted), the right edge of the last glyph in *end, and the pen after
// it is returned. Careful with loops that scan to a string's end: GCC turns
// a bare one into a call to strlen, which the firmware does not provide
// (the ARM faults, and the mock build can't tell).
static int layoutFrom(int pen, const char *s, int n, uint8_t *x, int *end, bool fixed) {
    int e = pen;
    for (int i = 0; i != n && s[i]; i++) {
        int px;
        if (fixed && (s[i] == 'i' || s[i] == ' ')) {
            // the exceptions to fixed pitch: 'i' and the space take 2 pixels
            px = pen + FIXED_INSET;
            e = px + 1;
            pen += 2;
        } else if (fixed && !glyph(s[i])->narrow && glyph(s[i])->width > FIXED_WIDTH) {
            // a wide glyph with no narrow version (m) keeps its width: its gap,
            // then all its columns
            px = pen + FIXED_INSET;
            e = px + glyph(s[i])->width;
            pen = e;
        } else if (fixed) {
            px = pen + FIXED_INSET;
            e = px + FIXED_WIDTH;
            pen += FIXED_CELL;
        } else {
            const Glyph *g = glyph(s[i]);
            px = pen;
            e = px + g->width;
            pen = e + ((g->flags & FONT_NOSPACE) ? 0 : FONT_GAP);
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
    int n = 0, pen = lineMargin(fixed);
    for (; text[n]; n++) {
        if (text[n] == '\t') {
            int end;
            layoutFrom(pen, text + n + 1, -1, 0, &end, fixed);
            int start = pen + (TEXT_PIXELS - lineMargin(fixed) - end);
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
    bool fixed = mode == TEXT_FIXED;
    headerFixed = fixed;

    // word wrap: fill each line with as many whole words as fit its pixels,
    // breaking a word only if it is longer than a line

    lineCount = 0;
    textUsed = 0;
    static char line[TEXT_LINE_MAX + 1];
    int used = 0; // characters on the line
    int pen = lineMargin(fixed); // where the next glyph goes
    int limit = TEXT_PIXELS - lineMargin(fixed);

    const char *p = body;
    while (*p && lineCount < TEXT_MAX_LINES) {

        if (*p == '\n') {
            // end of paragraph: flush the line, then a blank line
            if (used)
                storeLine(line, used, fixed);
            used = 0;
            pen = lineMargin(fixed);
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
            fixed = *p == TEXT_MARK_FIXED[0];
            pen = lineMargin(fixed);
            limit = TEXT_PIXELS - lineMargin(fixed);
            p++;
            continue;
        }

        if (*p == ' ' || *p == '\t') {
            p++;
            continue;
        }

        // a word
        const char *w = p;
        int wlen = 0;
        while (w[wlen] && w[wlen] != ' ' && w[wlen] != '\t' && w[wlen] != '\n' &&
               w[wlen] != TEXT_MARK_PROPORTIONAL[0] && w[wlen] != TEXT_MARK_FIXED[0])
            wlen++;

        if (used) {
            int end;
            layoutFrom(layoutFrom(pen, " ", 1, 0, 0, fixed), w, wlen, 0, &end, fixed);
            if (end > limit || used + 1 + wlen > TEXT_LINE_MAX) {
                storeLine(line, used, fixed);
                used = 0;
                pen = lineMargin(fixed);
                if (lineCount >= TEXT_MAX_LINES)
                    break;
            }
        }

        if (used) {
            line[used++] = ' ';
            pen = layoutFrom(pen, " ", 1, 0, 0, fixed);
        }

        for (int i = 0; i < wlen; i++) {
            int end;
            int next = layoutFrom(pen, w + i, 1, 0, &end, fixed);
            if (used == TEXT_LINE_MAX || end > limit) { // word longer than a line: break it
                storeLine(line, used, fixed);
                used = 0;
                pen = lineMargin(fixed);
                if (lineCount >= TEXT_MAX_LINES)
                    break;
                next = layoutFrom(pen, w + i, 1, 0, &end, fixed);
            }
            line[used++] = w[i];
            pen = next;
        }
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
NO_INIT static struct {
    uint8_t rows[TEMPLATES40][TEXT_ROWS][FONT_HEIGHT + 1][STORES40];
    uint8_t preRow[TEMPLATES40][STORES40]; // the hand-over line before the first row
    uint8_t slack[(FONT_HEIGHT + 1) * STORES40];
} packed40;
static auto &rows40 = packed40.rows;
static auto &preRow40 = packed40.preRow;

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
        if (text[c] == '\t' || text[c] == ' ')
            continue;
        const Glyph *g = glyphArt(text[c], fixed);
        unsigned mask = 0xFF;
        int px = TEXT_ORIGIN + penX[c];
        if (text[c] == ',' && px > 0)
            px--; // drawn a pixel left, into the gap after the previous glyph; spacing unchanged
        int byte = px >> 3, bit = px & 7;
        if (byte >= ROW_BYTES)
            continue;
        bool spill = bit && byte + 1 < ROW_BYTES;
        for (int line = 0; line < FONT_HEIGHT; line++) {
            unsigned v = g->rows[line] & mask;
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

static void makeDrawMasks() {
    uint8_t taken[ROW_BYTES] = {0};
    for (int t = 0; t < TEMPLATES40; t++) {
        uint8_t mine[ROW_BYTES] = {0};
        for (int i = 0; i < STORES40; i++) {
            int x = tables40[t][i];
            if (x < 0)
                x = -1 - x;
            for (int p = x; p < x + 8 && p < 160; p++)
                mine[p >> 3] |= 0x80 >> (p & 7);
        }
        for (int i = 0; i < ROW_BYTES; i++) {
            drawMask[t][i] = mine[i] & ~taken[i];
            taken[i] |= mine[i];
        }
    }
}

static void packLine40(uint8_t *out, int t, const uint8_t *own, const uint8_t *next) {
    for (int i = 0; i < STORES40; i++) {
        int x = tables40[t][i];
        if (x >= 0)
            out[i] = window(own, x) & window(drawMask[t], x);
        else
            out[i] = window(next, -1 - x) & window(drawMask[t], -1 - x);
    }
}

// pack a row: its glyph lines, then the hand-over line that leads into the
// next row's first line
static void packRow40(const RowBits bits, const uint8_t *nextFirst, int row) {
    for (int t = 0; t < TEMPLATES40; t++) {
        for (int line = 0; line < FONT_HEIGHT; line++)
            packLine40(rows40[t][row][line], t, bits[line], bits[line + 1]);
        packLine40(rows40[t][row][FONT_HEIGHT], t, bits[FONT_HEIGHT], nextFirst);
    }
}

static void packScreen() {

    static bool masksMade = false;
    if (!masksMade) {
        makeDrawMasks();
        masksMade = true;
    }

    // two rows' bitmaps, this one and the next (static: the stack is small)
    static RowBits a, b;
    uint8_t(*cur)[ROW_BYTES] = a, (*next)[ROW_BYTES] = b;

    bool fixed;
    const char *text = rowText(0, &fixed);
    rowBits(text, fixed, cur);
    for (int t = 0; t < TEMPLATES40; t++)
        packLine40(preRow40[t], t, cur[FONT_HEIGHT], cur[0]); // blank, leading into the header

    for (int r = 0; r < TEXT_ROWS; r++) {
        if (r + 1 < TEXT_ROWS) {
            text = rowText(r + 1, &fixed);
            rowBits(text, fixed, next);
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
static void clearLine40() {
    vcsWrite3(GRP0, 0); // 3
    vcsWrite3(GRP1, 0); // 6
    vcsJmp3();          // 9
    vcsJmp3();          // 12
    vcsNop2n(32);       // 76
}

void textKernel() {

    if (scrollShown < 0)
        packScreen();

    bool ntsc = activeSystem == SYSTEM_NTSC;
    uint8_t backCol = ntsc ? NTSC_BACK : PAL_BACK;
    uint8_t textCol = ntsc ? NTSC_TEXT : PAL_TEXT;
    uint8_t headerCol = ntsc ? NTSC_HEADER : PAL_HEADER;
    uint8_t headerTextCol = ntsc ? NTSC_HEADER_TEXT : PAL_HEADER_TEXT;

    int parity = textFrame++ & 1; // which template this frame draws with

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
    vcsNop2n(10);                               // 76

    // Line 2: park the players where this frame's template expects them. A
    // strobe completing c cycles into the line parks the player at 3c - 63;
    // both strobes come at cycle 23 or later, so the line's jumps go first.
    {
        const int *startPos = startPos40[parity];
        int c0 = (startPos[0] + 63) / 3, c1 = (startPos[1] + 63) / 3;
        int first = c0 < c1 ? c0 : c1, second = c0 < c1 ? c1 : c0;
        vcsJmp3();
        vcsJmp3();
        int cyc = 6;
        for (int target = first;; target = second) {
            int gap = target - 3 - cyc;
            if (gap & 1) {
                vcsJmp3();
                gap -= 3;
            }
            for (; gap > 0; gap -= 2)
                vcsNop2();
            vcsSta3((target == c0) ? RESP0 : RESPONE);
            cyc = target;
            if (target == second)
                break;
        }
        int gap = 76 - cyc;
        if (gap & 1) {
            vcsJmp3();
            gap -= 3;
        }
        for (; gap > 0; gap -= 2)
            vcsNop2();
    }

    // Line 3: colours; A, X and Y loaded with $FF for the bus-stuffed stores
    // (nothing in the kernel changes them again); the picture on at the end.
    vcsWrite5(REFP0, 0);              // 5
    vcsWrite5(REFP1, 0);              // 10
    vcsWrite5(COLUPF, 0);             // 15
    vcsWrite5(COLUBK, headerCol);     // 20
    vcsWrite5(COLUP0, headerTextCol); // 25
    vcsWrite5(COLUP1, headerTextCol); // 30
    vcsLdaForBusStuff2();             // 32
    vcsLdxForBusStuff2();             // 34
    vcsLdyForBusStuff2();             // 36
    vcsNop2n(16);                     // 68
    vcsWrite5(VBLANK, 0);             // 73
    vcsJmp3();                        // 76

    // the visible lines: blank ones, the hand-over line into the header, the header row
    for (int i = 0; i < PAD_TOP - 1; i++) {
        vcsJmp3();
        vcsJmp3();
        vcsNop2n(35); // 76
    }
    templateLine40(parity, preRow40[TEMPLATE_INDEX(0, parity)]);
    drawRow40(0, parity);

    // the gap under the header, in the body colours, then the header's
    // hand-over line so its tail stores land just before the first body row
    vcsWrite5(COLUBK, backCol); // 5
    vcsWrite5(COLUP0, textCol); // 10
    vcsWrite5(COLUP1, textCol); // 15
    vcsWrite3(GRP0, 0);         // 18
    vcsWrite3(GRP1, 0);         // 21
    vcsJmp3();                  // 24
    vcsNop2n(26);               // 76
    for (int i = 1; i < HEADER_GAP; i++)
        clearLine40();
    handOverLine40(0, parity);

    for (int r = 1; r < TEXT_ROWS; r++) {
        drawRow40(r, parity);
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
static void drawRow(const uint8_t (*row)[ROW32], bool startWithA) {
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
    vcsSta3(WSYNC);
}

void textKernel() {

    if (scrollShown < 0)
        packScreen();

    bool ntsc = activeSystem == SYSTEM_NTSC;
    uint8_t backCol = ntsc ? NTSC_BACK : PAL_BACK;
    uint8_t textCol = ntsc ? NTSC_TEXT : PAL_TEXT;
    uint8_t headerCol = ntsc ? NTSC_HEADER : PAL_HEADER;
    uint8_t headerTextCol = ntsc ? NTSC_HEADER_TEXT : PAL_HEADER_TEXT;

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
    // A, X and Y hold $FF from here: the stuffed stores need it
    vcsLdaForBusStuff2();
    vcsLdxForBusStuff2();
    vcsLdyForBusStuff2();
    vcsSta3(WSYNC);

    vcsSta3(HMCLR);
    vcsWrite5(HMP0, 0xC0);
    vcsWrite5(HMP1, 0x80);
    vcsWrite5(HMM0, 0x80); // with HMP1, for a first B line
    vcsNop2n(23);
    vcsJmp3();
    vcsWrite5(VBLANK, 0); // @72: the rest of this line is under the right mask
    vcsSta3(WSYNC);

    for (int i = 0; i < PAD_TOP; i++)
        vcsSta3(WSYNC);

    drawRow(rows32[0], even);

    vcsWrite5(COLUBK, backCol);
    vcsWrite5(COLUP0, textCol);
    vcsWrite5(COLUP1, textCol);
    for (int i = 0; i < HEADER_GAP; i++)
        vcsSta3(WSYNC);

    for (int r = 1; r < TEXT_ROWS; r++)
        drawRow(rows32[r], even);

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

    vcsStartOverblank();
}
#endif

// EOF
