# 32-column text, CDFJ+

![fixed-width](../doc/screenshot-cdfj-32-fixed.png)

The 32-column text kernel as a CDFJ+ ROM (64K, driver version 48), built on
Craig Daniels' CDFJ+ template
(https://github.com/Aganarr/CDFJplus-template). Unlike the ELF version in `../source`, the
6507 runs the kernel from ROM itself. That kernel is the PlusCart menu's
original `_KERNEL_A`/`_KERNEL_B`. Its patched immediates are now fast fetches
from data stream 0, which the ARM fills once a frame.

There is no missile fix. The ELF version's extras come from 3-cycle
bus-stuffed stores, which CDFJ+ does not have: a fast-fetch load plus a
store costs 5 cycles. The PlusCart menu's three undrawn pixel columns
(logical 88, 104 and 120) therefore stay dark. They fall on the blank gap
column of a fixed-width cell, so fixed-width text loses nothing. A
proportional glyph whose ink would land on one moves right until it clears,
which leaves uneven gaps near those columns (see "Proportional text must
dodge three pixels" below).

Text is fixed-width, 32 columns, by default. `make LAYOUT=proportional` builds
proportional text, with those uneven gaps.

## Building

Needs `arm-none-eabi-gcc` (see `TOOLCHAIN` in the Makefile) and DASM at
`../../dasm/bin/dasm`, beside this repo.

    make            # output/cdfj+_template.bin, fixed-width
    make LAYOUT=proportional
    make gopher     # build and run in Gopher2600
    make variants   # every layout and TV type, into roms/:
                    #   text32_{fixed,proportional}_{ntsc,pal,pal60}.bin

`TV_TYPE` (Makefile) is `NTSC` by default. `NTSC`, `PAL` and `PAL60` set the
frame (262 lines at 60 Hz, 312 at 50 Hz, or 262 at 60 Hz) and which colour of
each style is used (PAL60 uses the PAL ones). A ROM is built for one TV type, unlike the ELF version, which asks the
firmware. `AUTO` keeps the template's startup timing, but its two
measurements are only about 1% apart. This build's code layout alone made
Gopher2600 read PAL.

Colours come from styles, as in the ELF version: a table of background and
text colours for NTSC and PAL, and a marker at the start of a paragraph,
`TEXT_STYLE(2) "Careful!\n"`, that sets the style from there on. The
built-in styles are 0 body (brown), 1 header (grey), 2 white on red, 3 black
on yellow and 4 white on green; `textSetStyles` and `textSetHeaderStyle` in
`main/text.h` change them. A row's colours cover its glyph lines and the
blank line above it. The demo sets the greeting in red and the signature in
green. On SECAM, which takes colour from the luminance bits alone, the text
is white on black under a blue header whatever the style.

Controls: up and down scroll a line, left and right a page. A scroll waits
for the start of a frame pair, so every scroll position is shown for whole
pairs; held, the stick repeats every 8 frames.

## Proportional text must dodge three pixels

This kernel never draws logical pixels 88, 104 and 120 (screen 104, 120
and 136). Proportional text has to keep ink off them, or strokes go missing.

**Why they are dark.** Each line type draws 8 of the 16 eight-pixel pairs.
Line A re-strobes RESP0 at cycles 50 and 56, so its copies of P0 for pairs
11, 13 and 15 start a pixel late. The packer takes those bytes a pixel along,
so each covers pixels 8p+1 to 8p+8. Their first pixels (88, 104 and 120) are
then covered by no copy, on either line type or either frame. The last
pixel of each shifted pair belongs to the next pair, which line B draws, so
the packer clears it to avoid lighting it twice.

The ELF version lights these three pixels with missile 0, parked at screen
104 with NUSIZ0 = 3 (three copies 16 apart). That needs three ENAM0 writes
in line A between cycles 47 and 71, a stretch of back-to-back stores. With
bus stuffing each write is a single 3-cycle store. On CDFJ+ every data byte
needs a 2-cycle fast-fetch load first, and that stretch has no free cycles
for those loads, so the missile cannot be added.

**Fixed-width text** needs nothing. Cells are 4 pixels wide with the gap
column first, and 88, 104 and 120 are multiples of 4, so they always fall on
gap columns.

**Proportional text** dodges, in `place()` in `main/text.c`:

- Each glyph's ink columns are the OR of its 12 rows (`inks[]`, made in
  `textSet`).
- `darkHit()` checks whether ink drawn from pixel x lands on 88, 104 or 120.
  Glyphs wholly before 81 or after 120 skip the check.
- While it does, the glyph moves right a pixel. The pen moves with it, so
  everything after keeps its spacing from the moved glyph.
- The check uses where the glyph is drawn. A comma is drawn a pixel left of
  its pen (into the gap after the previous glyph), so it is checked there.
- Wrapping uses the same `place()`, so line breaks account for the moves.
  The header is laid out the same way.

**The cost** is a gap of a pixel or more before a glyph that moved. These
gaps show up mid-word near the three columns ("inclinati ons", "CD FJ+").
The 36-column ELF kernel has the same problem and hides most of it by
spreading each move over the word spaces before it (`spread36` in
`../textkernel/text.cpp`). That is not ported here: it would mean laying out
each line twice, and packing a row already takes most of an ARM call (see
below).

## The files

- `bank_1.asm`: the kernel (`kernel_00`): setup, the header row, 13 body
  rows. A row is a subroutine of 12 unrolled glyph lines, in two versions by
  the frame's parity (A first or B first).
- `main/text.c`: wrapping, scrolling and packing. There are two streams, one
  for rows that start with line A and one for B: a parity byte, the header's
  two colours, then for each row its glyph lines' 8 sprite bytes in the
  order each line loads them and the next row's two colours, which the
  kernel stores in the row's blank line. A row is written to both streams
  when it changes, the colours every frame, and DS0 points at one. Packing
  is slow on the ARM (about 15,000 cycles a proportional row), so a page's
  rows are split between the lower and upper VBlank calls. The body is
  wrapped a few lines at a time in the time those calls have left.
- `main/font_prop.h`: generated from `../textkernel/font.h` (`font[]`).
- `main/font_fixed.h`: generated from `../textkernel/font.h` (`fontFixed[]`).
- `main/franklin.h`: the demo text, from `../source/franklin.h`, with a few
  style markers.
- The rest is the template: the CDFJ+ driver, the frame loop (`bank_0.asm`),
  SaveKey, sound, and the unused demo kernel and states.
