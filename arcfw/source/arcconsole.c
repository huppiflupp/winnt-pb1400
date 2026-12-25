// Forked from the libogc console.c,
// changes made to imitate what an existing ARC firmware implementation does.
// for the PB1400: big-endian xRGB1555 frame buffer, mirrored to the serial port.

#include <stdio.h>
#include <stdlib.h>
#include <memory.h>
#include <string.h>
#include "arc.h"
#include "arcconsole.h"
#include "pb.h"

#define FONT_XSIZE		8
#define FONT_YSIZE		16
#define FONT_XFACTOR	1
#define FONT_YFACTOR	1
#define FONT_XGAP			0
#define FONT_YGAP			0
#define TAB_SIZE			4

typedef struct _console_data_s {
	void* destbuffer;
	unsigned char* font;
	int con_xres, con_yres, con_stride;
	int target_x, target_y, tgt_stride;
	int cursor_row, cursor_col;
	int saved_row, saved_col;
	int con_rows, con_cols;

	int foreground, background;
	unsigned int real_foreground, real_background;
	bool high_intensity, underscore, reverse;
} console_data_s;

//color table
static const unsigned int color_table[] =
{
  0x0000,		// 30 normal black
  0x5400,		// 31 normal red
  0x02a0,		// 32 normal green
  0x56a0,		// 33 normal yellow
  0x0015,		// 34 normal blue
  0x5415,		// 35 normal magenta
  0x02b5,		// 36 normal cyan
  0x56b5,		// 37 normal white
  0x294a,		// 30 bright black
  0x7d4a,		// 31 bright red
  0x2bea,		// 32 bright green
  0x7fea,		// 33 bright yellow
  0x295f,		// 34 bright blue
  0x7d5f,		// 35 bright magenta
  0x2bff,		// 36 bright cyan
  0x7fff,		// 37 bright white
};

static struct _console_data_s stdcon;
static struct _console_data_s* curr_con = NULL;

extern u8 console_font_8x16[];


#define PIX(con, x, y) (*(volatile unsigned short *)(((ULONG)(con)->destbuffer + (y) * (con)->con_stride + (x) * 2) ^ 6))

static void __console_fill(int x0, int y0, int x1, int y1, unsigned int color)
{
	for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) PIX(curr_con, x, y) = color;
}
static void __console_drawc(int c)
{
	console_data_s* con = curr_con;
	if (!con) return;
	int x0 = con->cursor_col * FONT_XSIZE, y0 = con->cursor_row * FONT_YSIZE;
	const unsigned char* pbits = &con->font[c * FONT_YSIZE];
	for (int y = 0; y < FONT_YSIZE; y++, pbits++)
		for (int x = 0; x < 8; x++)
			PIX(con, x0 + x, y0 + y) = (*pbits & (0x80 >> x)) ? con->real_foreground : con->real_background;
}
static void __console_clear_line(int line, int from, int to) {
	if (!curr_con || line >= curr_con->con_rows) return;
	__console_fill(from * FONT_XSIZE, line * FONT_YSIZE, to * FONT_XSIZE, (line + 1) * FONT_YSIZE, curr_con->real_background);
}
static void __console_clear(void)
{
	console_data_s* con = curr_con;
	if (!con) return;
	__console_fill(0, 0, con->con_xres, con->con_yres, con->real_background);
	con->cursor_row = con->cursor_col = con->saved_row = con->saved_col = 0;
}
static void __console_clear_from_cursor(void) {
	console_data_s* con;
	int cur_row;

	if (!(con = curr_con)) return;
	cur_row = con->cursor_row;

	__console_clear_line(cur_row, con->cursor_col, con->con_cols);

	while (cur_row++ < con->con_rows)
		__console_clear_line(cur_row, 0, con->con_cols);

}
static void __console_clear_to_cursor(void) {
	console_data_s* con;
	int cur_row;

	if (!(con = curr_con)) return;
	cur_row = con->cursor_row;

	__console_clear_line(cur_row, 0, con->cursor_col);

	while (cur_row--)
		__console_clear_line(cur_row, 0, con->con_cols);
}

void ArcConsoleInit(void* framebuffer, int xstart, int ystart, int xres, int yres, int stride)
{
	console_data_s* con = &stdcon;

	con->destbuffer = framebuffer;
	con->con_xres = xres;
	con->con_yres = yres;
	con->con_cols = (xres - xstart) / FONT_XSIZE;
	con->con_rows = (yres - ystart) / FONT_YSIZE;
	con->con_stride = con->tgt_stride = stride;
	con->target_x = xstart;
	con->target_y = ystart;
	con->cursor_row = 0;
	con->cursor_col = 0;
	con->saved_row = 0;
	con->saved_col = 0;

	con->font = console_font_8x16;

	con->foreground = 7;
	con->background = 0;
	con->real_foreground = color_table[7];
	con->real_background = color_table[0];
	con->high_intensity = false;
	con->underscore = false;
	con->reverse = false;

	curr_con = con;
}

static int __console_parse_escsequence(const BYTE* pchr)
{
	BYTE chr;
	console_data_s* con;
	int i;
	int parameters[3];
	int para;

	if (!curr_con) return -1;
	con = curr_con;

	/* set default value */
	para = 0;
	parameters[0] = 0;
	parameters[1] = 0;
	parameters[2] = 0;

	/* scan parameters */
	i = 0;
	chr = *pchr;
	while ((para < 3) && (chr >= '0') && (chr <= '9'))
	{
		while ((chr >= '0') && (chr <= '9'))
		{
			/* parse parameter */
			parameters[para] *= 10;
			parameters[para] += chr - '0';
			pchr++;
			i++;
			chr = *pchr;
		}
		para++;

		if (*pchr == ';')
		{
			/* skip parameter delimiter */
			pchr++;
			i++;
		}
		chr = *pchr;
	}

	/* get final character */
	chr = *pchr++;
	i++;
	switch (chr)
	{
		/////////////////////////////////////////
		// Cursor directional movement
		/////////////////////////////////////////
	case 'A':
	{
		curr_con->cursor_row -= parameters[0];
		if (curr_con->cursor_row < 0) curr_con->cursor_row = 0;
		break;
	}
	case 'B':
	{
		curr_con->cursor_row += parameters[0];
		if (curr_con->cursor_row >= curr_con->con_rows) curr_con->cursor_row = curr_con->con_rows - 1;
		break;
	}
	case 'C':
	{
		curr_con->cursor_col += parameters[0];
		if (curr_con->cursor_col >= curr_con->con_cols) curr_con->cursor_col = curr_con->con_cols - 1;
		break;
	}
	case 'D':
	{
		curr_con->cursor_col -= parameters[0];
		if (curr_con->cursor_col < 0) curr_con->cursor_col = 0;
		break;
	}
	/////////////////////////////////////////
	// Cursor position movement
	/////////////////////////////////////////
	case 'H':
	case 'f':
	{
		if (parameters[0] != 0) parameters[0]--;
		if (parameters[1] != 0) parameters[1]--;
		curr_con->cursor_col = parameters[1];
		curr_con->cursor_row = parameters[0];
		if (curr_con->cursor_row >= curr_con->con_rows) curr_con->cursor_row = curr_con->con_rows - 1;
		if (curr_con->cursor_col >= curr_con->con_cols) curr_con->cursor_col = curr_con->con_cols - 1;
		break;
	}
	/////////////////////////////////////////
	// Screen clear
	/////////////////////////////////////////
	case 'J':
	{
		if (parameters[0] == 0)
			__console_clear_from_cursor();
		else if (parameters[0] == 1)
			__console_clear_to_cursor();
		else
			__console_clear();

		break;
	}
	/////////////////////////////////////////
	// Line clear
	/////////////////////////////////////////
	case 'K':
	{
		if (parameters[0] == 0)
			__console_clear_line(curr_con->cursor_row, curr_con->cursor_col, curr_con->con_cols);
		else if (parameters[0] == 1)
			__console_clear_line(curr_con->cursor_row, 0, curr_con->cursor_col);
		else
			__console_clear_line(curr_con->cursor_row, 0, curr_con->con_cols);

		break;
	}
	/////////////////////////////////////////
	// Save cursor position
	/////////////////////////////////////////
	case 's':
	{
		con->saved_col = con->cursor_col;
		con->saved_row = con->cursor_row;
		break;
	}
	/////////////////////////////////////////
	// Load cursor position
	/////////////////////////////////////////
	case 'u':
		con->cursor_col = con->saved_col;
		con->cursor_row = con->saved_row;
		break;
		/////////////////////////////////////////
		// SGR Select Graphic Rendition
		/////////////////////////////////////////
	case 'm':
	{
		// handle 0 disable attributes
		if (parameters[0] == 0) {
			con->high_intensity = con->underscore = con->reverse = false;
		}
		// handle 1 enable high intensity
		else if (parameters[0] == 1) {
			con->high_intensity = true;
		}
		// handle 4 enable underscore
		else if (parameters[0] == 4) {
			con->underscore = true;
		}
		// handle 7 enable reverse
		else if (parameters[0] == 7) {
			con->reverse = true;
		}
		// handle 30-37 for foreground color changes
		else if ((parameters[0] >= 30) && (parameters[0] <= 37))
		{
			parameters[0] -= 30;

			if (parameters[1] == 1)
			{
				// Intensity: Bold makes color bright
				con->high_intensity = true;
			}
			con->foreground = parameters[0];
		}
		// handle 40-47 for background color changes
		else if ((parameters[0] >= 40) && (parameters[0] <= 47))
		{
			parameters[0] -= 40;

			con->background = parameters[0];
		}

		// recompute real foreground/background
		con->real_foreground = con->foreground;
		con->real_background = con->background;
		if (con->high_intensity) con->real_foreground += 8;
		if (con->reverse) {
			con->real_background = con->real_foreground;
			con->real_foreground = con->background;
		}
		con->real_background = color_table[con->real_background];
		con->real_foreground = color_table[con->real_foreground];
		break;
	}
	}

	return(i);
}

int ArcConsoleWrite(const BYTE* ptr, size_t len)
{
	size_t i = 0;
	const BYTE* tmp = ptr;
	console_data_s* con;
	BYTE chr;

	if (!curr_con) return -1;
	con = curr_con;
	if (!tmp || len <= 0) return -1;

	i = 0;
	while (*tmp != '\0' && i < len)
	{
		chr = *tmp++;
		i++;
		PbSerialPut(chr);
		if (chr == 0x9b || ((chr == 0x1b) && (*tmp == '[')))
		{
			/* escape sequence found */
			int k;

			if (chr != 0x9b) {
				tmp++;
				i++;
			}
			k = __console_parse_escsequence(tmp);
			for (int q = 0; q < k; q++) PbSerialPut(tmp[q]);
			tmp += k;
			i += k;
		}
		else
		{
			switch (chr)
			{
			case '\n':
			case 0xb: // VT
			case '\f': // FF
				con->cursor_row++;
				break;
			case '\r':
				con->cursor_col = 0;
				break;
			case '\b':
				con->cursor_col--;
				if (con->cursor_col < 0)
				{
					con->cursor_col = 0;
				}
				break;
			case '\t':
				if (con->cursor_col % TAB_SIZE) con->cursor_col += (con->cursor_col % TAB_SIZE);
				else con->cursor_col += TAB_SIZE;
				break;
			default:
				__console_drawc(chr);
				con->cursor_col++;

				if (con->cursor_col >= con->con_cols)
				{
					con->cursor_col = con->con_cols - 1; // do not wrap around, says jazz arc fw impl
				}
			}
		}

		if (con->cursor_row >= con->con_rows)
		{
			/* if bottom border reached scroll */
			// (the frame buffer is only ever moved in aligned words, so the address munging cancels out)
			volatile unsigned int *d = con->destbuffer, *f = con->destbuffer + con->con_stride * FONT_YSIZE;
			for (unsigned int n = con->con_stride * (con->con_rows - 1) * FONT_YSIZE / 4; n; n--) *d++ = *f++;
			__console_clear_line(con->con_rows - 1, 0, con->con_cols);
			con->cursor_row--;
		}
	}

	return i;
}

void ArcConsoleGetStatus(PARC_DISPLAY_STATUS Status) {
	if (curr_con == NULL) return;
	Status->CursorXPosition = curr_con->cursor_col;
	Status->CursorYPosition = curr_con->cursor_row;
	Status->CursorMaxXPosition = curr_con->con_cols;
	Status->CursorMaxYPosition = curr_con->con_rows;
	Status->ForegroundColor = curr_con->foreground;
	Status->BackgroundColor = curr_con->background;
	Status->HighIntensity = curr_con->high_intensity;
	Status->Underscored = curr_con->underscore;
	Status->ReverseVideo = curr_con->reverse;
}