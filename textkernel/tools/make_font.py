#!/usr/bin/env python3
"""Build ../font.h from ../font.txt, the editable font: two definitions of
every character, one for proportional text and one for fixed-width.

font.txt holds one glyph per block: a header line, then 12 rows of pixel
art, '#' for a lit pixel and '.' for dark. A proportional glyph's width is
its art's width (1 to 8 pixels), and the renderer adds a 1-pixel gap after
it unless the header carries the "nospace" flag. A block flagged "fixed" is
the character's fixed-width version: 3 columns, drawn after the cell's
blank column in a 4-pixel cell. Header syntax:

    @ 65 A [nospace]        the ASCII code, the character (ignored, just a
    @ 65 A fixed            reminder), then any flags

    python3 make_font.py                       font.txt -> font.h
    python3 make_font.py import font.c         PlusCart font.c -> font.txt (start
                                               over; existing font.txt is replaced)
    python3 make_font.py import-fixed font.c   PlusCart font.c -> the fixed blocks
                                               (replaces them; proportional kept)

The import takes the PlusCart menu's default font, Glacier Belle, with its
shared punctuation (source/STM32firmware/PlusCart/Src/font.c in
https://github.com/Al-Nafuur/United-Carts-of-Atari), whose glyphs are 3
pixels wide in a 4-pixel cell. "import" trims each glyph to its used
columns for the proportional set (the space is given a width of 2) and
takes the fixed set as it is; "import-fixed" redoes only the fixed set. Hand
edits in font.txt survive a rebuild, not a re-import.
"""

import os
import re
import sys

LINES = 12
FIRST, LAST = 32, 126
MAX_WIDTH = 8
FLAGS = {"nospace": "FONT_NOSPACE"}
FIXED = "fixed"  # a block flagged fixed: the character's fixed-width version
FIXED_WIDTH = 3

HERE = os.path.dirname(os.path.abspath(__file__))
TXT = os.path.join(HERE, "..", "font.txt")
HDR = os.path.join(HERE, "..", "font.h")

# PlusCart glyph numbers in sharedFont[] (enum charNumbers in its font.h)
COMMON = {  # shared punctuation, glyphs 0..32
    " ": 0, "!": 1, '"': 2, "#": 3, "$": 4, "%": 5, "&": 6, "'": 7, "(": 8, ")": 9,
    "*": 10, "+": 11, ",": 12, "-": 13, ".": 14, "/": 15, ":": 16, ";": 17,
    "<": 18, "=": 19, ">": 20, "?": 21, "@": 22, "[": 23, "]": 24, "\\": 25,
    "^": 26, "_": 27, "`": 28, "{": 29, "}": 30, "|": 31, "~": 32,
}
GLACIER = 275  # CH_PELL_QUESTION, then 0-9, A-Z, a-z
GLYPHS_TOTAL = 340


def pluscart_glyphs(path):
    """the PlusCart font's 12 rows (3 columns, bits 2 left .. 0) per character"""
    src = open(path).read()
    body = src[src.index("sharedFont[] = {"):]
    values = [int(v, 2) for v in re.findall(r"0b([01]{4})", body)]
    if len(values) != GLYPHS_TOTAL * LINES:
        sys.exit(f"expected {GLYPHS_TOTAL * LINES} nibbles, found {len(values)}")
    glyphs = [values[i:i + LINES] for i in range(0, len(values), LINES)]

    def nibbles(ch):
        if ch in COMMON and ch != "?":
            return glyphs[COMMON[ch]]
        if ch == "?":
            return glyphs[GLACIER]
        if ch.isdigit():
            return glyphs[GLACIER + 1 + ord(ch) - ord("0")]
        if ch.isupper():
            return glyphs[GLACIER + 11 + ord(ch) - ord("A")]
        return glyphs[GLACIER + 37 + ord(ch) - ord("a")]

    return {code: nibbles(chr(code)) for code in range(FIRST, LAST + 1)}


def header_flags(fields):
    """a header's flags: the words after the code (the character itself is a
    single one, and absent for the space)"""
    return [f for f in fields[1:] if len(f) > 1]


FIXED_INTRO = [
    "# ---------------------------------------------------------------------------",
    "# The fixed-width set: 3 columns per character, drawn after the cell's blank",
    "# column in a 4-pixel cell. From font.c as it is (make_font.py import-fixed).",
    "",
]


def fixed_blocks(glyphs):
    out = list(FIXED_INTRO)
    for code in range(FIRST, LAST + 1):
        out.append(f"@ {code} {chr(code)} {FIXED}")
        for v in glyphs[code]:
            out.append("".join("#" if (v >> (FIXED_WIDTH - 1 - i)) & 1 else "." for i in range(FIXED_WIDTH)))
        out.append("")
    return out


def import_fixed(path):
    """replace font.txt's fixed blocks with font.c's glyphs, keeping the rest"""
    glyphs = pluscart_glyphs(path)
    lines = open(TXT).read().split("\n")
    if FIXED_INTRO[0] in lines:
        lines = lines[:lines.index(FIXED_INTRO[0])]
    keep, i = [], 0
    while i < len(lines):  # drop any fixed blocks above the section
        if lines[i].startswith("@") and FIXED in header_flags(lines[i][1:].split()):
            i += 1 + LINES
            while i < len(lines) and not lines[i].strip():
                i += 1
            continue
        keep.append(lines[i])
        i += 1
    while keep and not keep[-1].strip():
        keep.pop()
    with open(TXT, "w") as f:
        f.write("\n".join(keep + [""] + fixed_blocks(glyphs)))
    print(f"wrote the fixed set into {os.path.relpath(TXT)}; now run make_font.py to build font.h")


def import_pluscart(path):
    glyphs = pluscart_glyphs(path)

    out = [
        "# Font for the text screen: a proportional and a fixed-width set. Built into",
        "# font.h by tools/make_font.py.",
        "#",
        "# One block per glyph: '@ <ascii code> <char> [flags]' then 12 rows of '#' and '.'.",
        "# The width of the art is the glyph's width (1 to 8). The renderer puts one",
        "# blank pixel after a glyph unless it has the flag 'nospace'.",
        "#",
        "# Imported from Glacier Belle, the PlusCart menu's default font (font.c in",
        "# https://github.com/Al-Nafuur/United-Carts-of-Atari), each glyph trimmed to",
        "# its used columns.",
        "",
    ]
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        rows = glyphs[code]
        used = 0
        for v in rows:
            used |= v & 7
        if used == 0:
            width, shift = 2, 0  # the space
        else:
            # columns are bits 2 (left) .. 0; drop empty ones on either side
            left = 2
            while not (used >> left) & 1:
                left -= 1
            right = 0
            while not (used >> right) & 1:
                right += 1
            width, shift = left - right + 1, right
        out.append(f"@ {code} {ch}")
        for v in rows:
            v = (v & 7) >> shift
            out.append("".join("#" if (v >> (width - 1 - i)) & 1 else "." for i in range(width)))
        out.append("")
    out += fixed_blocks(glyphs)
    with open(TXT, "w") as f:
        f.write("\n".join(out))
    print(f"wrote {os.path.relpath(TXT)} ({LAST - FIRST + 1} glyphs, both sets); now run make_font.py to build font.h")


def build():
    glyphs = {}
    fixeds = {}
    lines = open(TXT).read().split("\n")
    i = 0
    while i < len(lines):
        line = lines[i].strip()
        i += 1
        if not line or line.startswith("#"):
            continue
        if not line.startswith("@"):
            sys.exit(f"font.txt:{i}: expected a glyph header, got {line!r}")
        fields = line[1:].split()
        code = int(fields[0])
        words = header_flags(fields)
        fixed = FIXED in words
        flags = [f for f in words if f in FLAGS]
        bad = [f for f in words if f not in FLAGS and f != FIXED]
        if bad:
            sys.exit(f"font.txt:{i}: unknown flag(s) {bad} for glyph {code}")
        rows = lines[i:i + LINES]
        i += LINES
        if len(rows) != LINES or any(not re.fullmatch(r"[#.]+", r) for r in rows):
            sys.exit(f"font.txt:{i}: glyph {code} needs {LINES} rows of '#' and '.'")
        width = len(rows[0])
        if any(len(r) != width for r in rows) or not 1 <= width <= MAX_WIDTH:
            sys.exit(f"font.txt:{i}: glyph {code} rows must all be 1 to {MAX_WIDTH} wide")
        bits = [int(r.replace("#", "1").replace(".", "0"), 2) << (8 - width) for r in rows]
        if fixed:
            if width != FIXED_WIDTH or flags:
                sys.exit(f"font.txt:{i}: the fixed version of glyph {code} must be {FIXED_WIDTH} pixels, no flags")
            if code in fixeds:
                sys.exit(f"font.txt:{i}: fixed glyph {code} defined twice")
            fixeds[code] = bits
            continue
        if code in glyphs:
            sys.exit(f"font.txt:{i}: glyph {code} defined twice")
        glyphs[code] = (width, flags, bits)

    missing = [c for c in range(FIRST, LAST + 1) if c not in glyphs]
    if missing:
        sys.exit(f"font.txt: glyphs missing for codes {missing}")
    missing = [c for c in range(FIRST, LAST + 1) if c not in fixeds]
    if missing:
        sys.exit(f"font.txt: fixed versions missing for codes {missing}")

    out = [
        "// Generated by tools/make_font.py from font.txt - do not edit",
        "// Glacier Belle, the PlusCart menu's default font: font[] made proportional,",
        "// fontFixed[] the fixed-width set, one of each per character.",
        "//",
        "// Each glyph has a width in pixels (1 to 8) and 12 rows, top first, with",
        "// the leftmost pixel in bit 7. Proportional text advances FONT_GAP pixels",
        "// past a glyph unless FONT_NOSPACE is set in its flags. Fixed-width text",
        "// draws fontFixed[] glyphs, 3 pixels wide, after the blank column of a",
        "// 4-pixel cell.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define FONT_FIRST {FIRST}",
        f"#define FONT_LAST {LAST}",
        f"#define FONT_HEIGHT {LINES}",
        "#define FONT_GAP 1",
        "",
        "enum {",
        "    FONT_NOSPACE = 1, // no gap after this glyph",
        "};",
        "",
        "struct Glyph {",
        "    uint8_t width;",
        "    uint8_t flags;",
        "    uint8_t rows[FONT_HEIGHT];",
        "};",
        "",
        "const Glyph font[FONT_LAST - FONT_FIRST + 1] = {",
    ]
    def name(code):
        return chr(code) if chr(code) != "\\" else "backslash"
    for code in range(FIRST, LAST + 1):
        width, flags, bits = glyphs[code]
        f = " | ".join(FLAGS[x] for x in flags) or "0"
        rows = ", ".join(f"0x{v:02x}" for v in bits)
        out.append(f"    {{{width}, {f}, {{{rows}}}}}, // {code} {name(code)}")
    out.append("};")
    out.append("")
    out.append("const Glyph fontFixed[FONT_LAST - FONT_FIRST + 1] = {")
    for code in range(FIRST, LAST + 1):
        rows = ", ".join(f"0x{v:02x}" for v in fixeds[code])
        out.append(f"    {{{FIXED_WIDTH}, 0, {{{rows}}}}}, // {code} {name(code)}")
    out.append("};")
    out.append("")
    out.append("// EOF")
    with open(HDR, "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"wrote {os.path.relpath(HDR)} ({len(glyphs)} glyphs)")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "import":
        import_pluscart(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == "import-fixed":
        import_fixed(sys.argv[2])
    elif len(sys.argv) == 1:
        build()
    else:
        sys.exit(__doc__)
