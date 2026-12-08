#include "main.h"
#include "text.h"
#include "font_fixed.h"
#include "font_prop.h"

// The PlusCart menu kernel draws a row's glyph lines with two scanline
// patterns, A and B, alternating down the row: A draws the 8-pixel character
// pairs 0 2 4 6 8 11 13 15 and B the rest, and every frame the row starts
// with the other one (the parity), so each pixel is lit on alternate frames.
// The last three pairs of pattern A land a pixel right of where they should
// (late P0 copies), so their bytes are taken a pixel further along; their
// first pixels (88, 104 and 120) are never drawn. Fixed-width text keeps them
// on a cell's blank gap column; a proportional glyph whose ink would land on
// one moves right until it clears (dodging).
//
// The kernel fast-fetches its sprite bytes from DS0, in the order each line
// loads them: a stream is the parity, the header's background and text
// colours, then for each row its glyph lines' 8 bytes in that line's
// pattern's order and the next row's two colours (stored in the row's blank
// line). There are two, one for each parity: a row's bytes go to both as it
// is packed, the colours each frame, and DS0 is just pointed at one.

#define PAIRS 16
#define PIXELS 128

static const unsigned char orderA[8] = {2, 4, 0, 11, 13, 6, 8, 15};
static const unsigned char orderB[8] = {9, 5, 7, 1, 3, 10, 12, 14};

static const char *header;
static bool fixedText;
static const char *lineAt[TEXT_MAX_LINES]; // each wrapped line: its start in the body
static unsigned char lineLen[TEXT_MAX_LINES];
static int lineCount;
static int scroll;
static int scrollShown = -1; // scroll the rows were packed for
static int repack(int most);
static int pendFrom; // the first body row still to pack, or 0

#define HEAD 3                                // parity, the header's colours
#define GLYPH_BYTES (FONT_HEIGHT * 8)         // a row's glyph lines
#define ROW_STREAM (GLYPH_BYTES + 2)          // and the next row's colours
#define STREAM (HEAD + TEXT_ROWS * ROW_STREAM) // a stream's bytes
static unsigned char parity;

// ---------------------------------------------------------------------------
// styles

static const TextStyle defaultStyles[] = {
    //  NTSC back, text   PAL back, text
    {0xF2, 0x08, 0x22, 0x0A}, // 0 body: brown
    {0x04, 0x0A, 0x04, 0x0A}, // 1 header: grey
    {0x42, 0x0E, 0x64, 0x0E}, // 2 white on red
    {0x1E, 0x00, 0x2E, 0x00}, // 3 black on yellow
    {0xC2, 0x0E, 0x52, 0x0E}, // 4 white on green
};
static const TextStyle *styles = defaultStyles;
static int styleCount = sizeof defaultStyles / sizeof defaultStyles[0];
static int headerStyle = TEXT_STYLE_HEADER;
static unsigned char lineStyle[TEXT_MAX_LINES]; // each wrapped line's style
static unsigned char wrapStyle;                 // the style wrap is in

void textSetStyles(const TextStyle *table, int count) {
    styles = table;
    styleCount = count;
}

void textSetHeaderStyle(int style) { headerStyle = style; }

// A style's colours on this console. SECAM takes its colour from the
// luminance bits alone (2 blue, 14 white): there the body is white on black
// under a blue header, whatever the style.
static void styleColours(int style, unsigned char *out) {
    if (tv_type == _TV_TYPE_SECAM) {
        out[0] = style == headerStyle ? 0x02 : 0x00;
        out[1] = 0x0E;
        return;
    }
    const TextStyle *s = &styles[style < styleCount ? style : 0];
#if TEXT_PAL60
    bool ntsc = false; // the 60 Hz frame with the PAL colours
#else
    bool ntsc = tv_type == _TV_TYPE_60HZ;
#endif
    out[0] = ntsc ? s->ntscBack : s->palBack;
    out[1] = ntsc ? s->ntscText : s->palText;
}

// ---------------------------------------------------------------------------
// layout

static unsigned char inks[95]; // each proportional glyph's columns with ink

static inline int glyphIndex(char c) {
    return c > FONT_FIRST && c <= FONT_LAST ? c - FONT_FIRST : 0;
}

// does ink drawn from pixel x land on an undrawn pixel?
static bool darkHit(int x, unsigned ink) {
    if (x + 8 <= 88 || x > 120)
        return false;
    static const unsigned char dark[3] = {88, 104, 120};
    for (int i = 0; i < 3; i++) {
        int k = dark[i] - x;
        if (k >= 0 && k < 8 && (ink & (0x80 >> k)))
            return true;
    }
    return false;
}

// Place character s[0] at the pen: where its art is drawn (*x), the right
// edge of its ink (*end), and the pen after it, returned. A comma is drawn a
// pixel left, into the gap after the glyph before; a comma or full stop
// tucks in a column under an r's arm.
static int place(int pen, const char *s, int *x, int *end) {
    if (fixedText) {
        *x = pen + 1; // a gap column, then 3 of glyph
        *end = pen + 4;
        return pen + 4;
    }
    const Glyph *g = &fontProp[glyphIndex(*s)];
    int tuck = *s == ',' && pen > 0;
    int px = pen;
    while (darkHit(px - tuck, inks[glyphIndex(*s)]))
        px++;
    *x = px - tuck;
    *end = px + g->width;
    pen = *end + ((g->flags & FONT_NOSPACE) ? 0 : FONT_GAP);
    if (s[0] == 'r' && (s[1] == ',' || s[1] == '.'))
        pen--;
    return pen;
}

static void addLine(const char *s, int n) {
    if (lineCount < TEXT_MAX_LINES) {
        lineAt[lineCount] = s;
        lineLen[lineCount] = n;
        lineStyle[lineCount] = wrapStyle;
        lineCount++;
    }
}

// Wrapping goes on a little at a time (wrap): the whole body at once would
// take longer than one ARM call can. Where it has reached, and the end of
// the paragraph it is in (0 between paragraphs).
static const char *wrapAt, *paraEnd;

// wrap up to most more lines: greedy, breaking at the last space that fits,
// or mid-word if none does
static void wrap(int most) {
    while (most > 0) {
        const char *p = wrapAt;
        if (!paraEnd) {
            if (!*p)
                return; // all wrapped
            if (lineCount) {
                addLine(p, 0); // the blank line between paragraphs
                most--;
            }
            while (p[0] == TEXT_STYLE(0)[0] && p[1] >= '0' && p[1] <= '9') {
                wrapStyle = (unsigned char)(p[1] - '0'); // a style for this paragraph on
                p += 2;
            }
            wrapAt = p;
            paraEnd = p;
            while (*paraEnd && *paraEnd != '\n')
                paraEnd++;
        }
        while (p < paraEnd && *p == ' ')
            p++;
        if (p == paraEnd) {
            wrapAt = *paraEnd ? paraEnd + 1 : paraEnd;
            paraEnd = 0;
            continue;
        }
        int pen = 0, n = 0, space = -1;
        while (p + n < paraEnd) {
            int x, e;
            int next = place(pen, p + n, &x, &e);
            if (p[n] == ' ')
                space = n;
            else if (e > PIXELS)
                break;
            pen = next;
            n++;
        }
        int len = n, step = n;
        if (p + n < paraEnd) { // broken
            if (space > 0)
                len = space, step = space + 1;
            else if (n == 0)
                len = step = 1;
        }
        while (len > 0 && p[len - 1] == ' ')
            len--;
        addLine(p, len);
        most--;
        wrapAt = p + step;
    }
}

void textSet(const char *head, const char *body, bool fixed) {
    for (int c = 0; c < 95; c++) {
        unsigned v = 0;
        for (int line = 0; line < FONT_HEIGHT; line++)
            v |= fontProp[c].rows[line];
        inks[c] = v;
    }
    RAM[_text_stream] = 0;
    RAM[_text_stream + STREAM] = 1;
    wrapStyle = TEXT_STYLE_BODY;
    header = head;
    fixedText = fixed;
    lineCount = 0;
    scroll = 0;
    scrollShown = -1;
    wrapAt = body;
    paraEnd = 0;
    wrap(TEXT_BODY_ROWS); // the first screen
}

void textUpdate(void) {
    int maxScroll = lineCount - TEXT_BODY_ROWS;
    if (maxScroll < 0)
        maxScroll = 0;
    static int pending; // a step waiting for the start of a frame pair
    if (p0_u)
        pending--;
    else if (p0_d)
        pending++;
    else if (p0_l)
        pending -= TEXT_BODY_ROWS;
    else if (p0_r)
        pending += TEXT_BODY_ROWS;
    // Scroll only before the first frame of a pair (textPack flips the
    // parity to 0 for it): each frame lights half the pixels and its partner
    // the other half, so a scroll between the two would show half of each
    // position for a frame. The framework repeats every 8 frames, an even
    // number.
    if (pending && parity == 1) {
        scroll += pending;
        pending = 0;
        if (scroll > maxScroll)
            scroll = maxScroll;
        if (scroll < 0)
            scroll = 0;
    }
    // the rest of the body, in the time the rows leave: wrapping a line
    // takes about a third of packing a row
    int rows = repack(6);
    if (rows < 2)
        wrap(rows ? 4 : 12);
}

// ---------------------------------------------------------------------------
// packing

// A row's pair bytes are its bitmap's bytes, glyphs drawn straight in; then
// pairs 11, 13 and 15 are taken a pixel along. Their last pixel would be the
// next pair's first, which pattern B draws (drawn by both it would be twice
// as bright), so a shifted pair is just its own byte moved left. The bytes go
// to both streams, each line's in its pattern's order.
static void packRow(int r, const char *s, int n) {
    static unsigned char bits[FONT_HEIGHT][PAIRS];
    myMemset(&bits[0][0], 0, sizeof bits);
    int pen = 0;
    for (int c = 0; c < n; c++) {
        int x, e;
        pen = place(pen, s + c, &x, &e);
        if (s[c] == ' ' || x >= PIXELS)
            continue;
        const unsigned char *rows = fixedText ? fontFixed[glyphIndex(s[c])] : fontProp[glyphIndex(s[c])].rows;
        int byte = x >> 3, bit = x & 7;
        bool spill = bit && byte + 1 < PAIRS;
        for (int line = 0; line < FONT_HEIGHT; line++) {
            unsigned v = rows[line];
            if (!v)
                continue;
            bits[line][byte] |= v >> bit;
            if (spill)
                bits[line][byte + 1] |= (unsigned char)(v << (8 - bit));
        }
    }
    unsigned char *a = &RAM[_text_stream + HEAD + r * ROW_STREAM]; // rows start with A
    unsigned char *b = a + STREAM;                              // with B
    for (int line = 0; line < FONT_HEIGHT; line++) {
        unsigned char *g = bits[line];
        g[11] <<= 1;
        g[13] <<= 1;
        g[15] <<= 1;
        const unsigned char *oa = (line & 1) ? orderB : orderA, *ob = (line & 1) ? orderA : orderB;
        for (int i = 0; i < 8; i++) {
            *a++ = g[oa[i]];
            *b++ = g[ob[i]];
        }
    }
}

static void packBody(int r) {
    int line = scroll + r - 1;
    if (line < lineCount)
        packRow(r, lineAt[line], lineLen[line]);
    else
        packRow(r, "", 0);
}

// Bring the rows up to the scroll, packing at most `most` body rows: a whole
// screen takes longer than one ARM call can (about 15000 ARM cycles a row),
// so a page's rows are shared between the lower VBlank (textUpdate) and the
// upper (textPack), and are all done before the kernel
static int repack(int most) {
    if (!header)
        return 0; // no text yet: the rows stay blank
    int packedRows = 0;
    if (scrollShown < 0) {
        int n = 0;
        while (header[n])
            n++;
        packRow(0, header, n);
        packedRows++;
    }
    if (scroll != scrollShown) {
        int d = scrollShown < 0 ? TEXT_BODY_ROWS : scroll - scrollShown;
        if (d == 1 || d == -1) { // a line: move the rows, pack the new one
            for (int k = 0; k < 2; k++) {
                unsigned char *rows = &RAM[_text_stream + k * STREAM + HEAD];
                if (d > 0)
                    myMemcpy(rows + ROW_STREAM, rows + 2 * ROW_STREAM, ROW_STREAM * (TEXT_BODY_ROWS - 1));
                else
                    for (int r = TEXT_ROWS - 1; r > 1; r--)
                        myMemcpy(rows + r * ROW_STREAM, rows + (r - 1) * ROW_STREAM, ROW_STREAM);
            }
            packBody(d > 0 ? TEXT_ROWS - 1 : 1);
            packedRows++;
        } else
            pendFrom = 1;
        scrollShown = scroll;
    }
    while (pendFrom && pendFrom < TEXT_ROWS && most-- > 0) {
        packBody(pendFrom++);
        packedRows++;
    }
    if (pendFrom >= TEXT_ROWS)
        pendFrom = 0;
    return packedRows;
}

// Every row's colours, in both streams: the header's after the parity, each
// body row's after the row above it (the last row's trailer, after the last
// row, colours the bottom margin: the body style). Rewritten every frame, so
// they follow the scroll whatever moved the rows.
static void colourRows(void) {
    unsigned char c[2];
    for (int r = 0; r <= TEXT_ROWS; r++) {
        int line = scrollShown + r - 1;
        styleColours(r == 0 ? headerStyle : r < TEXT_ROWS && line < lineCount ? lineStyle[line] : TEXT_STYLE_BODY, c);
        int at = r == 0 ? 1 : HEAD + (r - 1) * ROW_STREAM + GLYPH_BYTES;
        for (int k = 0; k < 2; k++) {
            RAM[_text_stream + k * STREAM + at] = c[0];
            RAM[_text_stream + k * STREAM + at + 1] = c[1];
        }
    }
}

void textPack(void) {
    repack(7);
    if (header)
        colourRows();

    parity ^= 1;
    setPointer(DS0PTR, _text_stream + parity * STREAM);
}
