// Stubs for the mock link only (see the makefile). That link exists to catch
// symbols the cartridge firmware will not provide; it pulls in the mock
// library's C runtime, whose stdio wants these system calls, and newlib's
// stand-in versions would each print a linker warning. They are never run.
// Nothing here goes into textdraw.bin.

extern "C" {
int _close(int) { return -1; }
int _lseek(int, int, int) { return -1; }
int _read(int, char *, int) { return -1; }
int _write(int, const char *, int) { return -1; }
}

// EOF
