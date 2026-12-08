# 32-column text, CDFJ+

![proportional](../doc/screenshot-cdfj-32-proportional.png)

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
which leaves uneven gaps near those columns.

Text is proportional by default; `make LAYOUT=fixed` builds 32 fixed-width
columns.

## Building

Needs `arm-none-eabi-gcc` (see `TOOLCHAIN` in the Makefile) and DASM at
`../../dasm/bin/dasm`, beside this repo.

    make            # output/cdfj+_template.bin, proportional
    make LAYOUT=fixed
    make gopher     # build and run in Gopher2600

`TV_TYPE` (Makefile) is `NTSC` by default. `NTSC` and `PAL` set the frame to
60 or 50 Hz. `AUTO` keeps the template's startup timing, but its two
measurements are only about 1% apart. This build's code layout alone made
Gopher2600 read PAL.

Controls: up and down scroll a line, left and right a page.

## The files

- `bank_1.asm`: the kernel (`kernel_00`): setup, the header row, 13 body
  rows. A row is a subroutine of 12 unrolled glyph lines, in two versions by
  the frame's parity (A first or B first).
- `main/text.c`: wrapping, scrolling and packing. There are two streams, one
  for rows that start with line A and one for B: a parity byte, then each
  glyph line's 8 sprite bytes in the order that line loads them. A row is
  written to both when it changes, and each frame DS0 points at one. Packing
  is slow on the ARM (about 15,000 cycles a proportional row), so a page's
  rows are split between the lower and upper VBlank calls. The body is
  wrapped a few lines at a time in the time those calls have left.
- `main/font_prop.h`: generated from `../textkernel/font.h` (`font[]`).
- `main/font_fixed.h`: generated from `../textkernel/font.h` (`fontFixed[]`).
- `main/franklin.h`: the demo text, from `../source/franklin.h`.
- The rest is the template: the CDFJ+ driver, the frame loop (`bank_0.asm`),
  SaveKey, sound, and the unused demo kernel and states.
