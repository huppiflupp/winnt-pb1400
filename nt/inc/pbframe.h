// Fast path for programs that draw 8 bit pictures of 320 x 200 themselves (Doom): DrawEscape(dc, PB_ESC_FRAME, sizeof(PB_FRAME_ARG), &arg).
// The display driver writes the pixels doubled straight to the screen, and only those that have changed. Result 0: use BitBlt.
#define PB_ESC_FRAME 0x5042
typedef struct { UCHAR New[64000], Old[64000]; ULONG Pal[256]; } PB_FRAME;	// Pal: xRGB 1555 twice; Old: maintained by the driver
typedef struct { LONG x, y; PB_FRAME *f; ULONG From, To, Mode; } PB_FRAME_ARG;	// position on the screen (x: multiple of 4); lines From..To-1 are drawn in any case; Mode 1: 8 byte writes
