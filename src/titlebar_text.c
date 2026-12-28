#include <stdlib.h>
#include <string.h>

#include <fcft/fcft.h>
#include <pixman.h>

#include "titlebar_text.h"

struct TextFont {
	struct fcft_font *font;
	char *name;
};

/* The titlebars use one shared font (the titlebar_font_* functions below); the
 * menu opens its own TextFont handles.  fcft is initialised when the first font
 * is opened and shut down when the last one is closed. */
static TextFont *deffont;
static int fcft_users;

typedef struct {
	const struct fcft_glyph *g;
	long x;			/* pen position where this glyph starts */
} Cell;

static int
fcft_acquire(void)
{
	if (!fcft_users && !fcft_init(FCFT_LOG_COLORIZE_NEVER, false, FCFT_LOG_CLASS_ERROR))
		return -1;
	fcft_users++;
	return 0;
}

static void
fcft_release(void)
{
	if (fcft_users > 0 && --fcft_users == 0)
		fcft_fini();
}

TextFont *
text_font_open(const char *name)
{
	TextFont *tf;
	struct fcft_font *f;
	const char *names[1];
	char *clean;
	size_t len;

	if (!name || !*name)
		return NULL;
	if (fcft_acquire() != 0)
		return NULL;

	/* a stray trailing blank ("...antialias=false ") would end up in the
	 * value of the last fontconfig attribute */
	clean = strdup(name);
	if (!clean) {
		fcft_release();
		return NULL;
	}
	for (len = strlen(clean); len > 0 && (clean[len - 1] == ' '
			|| clean[len - 1] == '\t'); len--)
		clean[len - 1] = '\0';

	names[0] = clean;
	f = *clean ? fcft_from_name(1, names, NULL) : NULL;
	if (!f) {
		free(clean);
		fcft_release();
		return NULL;
	}
	tf = calloc(1, sizeof(*tf));
	if (!tf) {
		fcft_destroy(f);
		free(clean);
		fcft_release();
		return NULL;
	}
	tf->font = f;
	tf->name = strdup(name);
	free(clean);
	return tf;
}

void
text_font_close(TextFont *tf)
{
	if (!tf)
		return;
	fcft_destroy(tf->font);
	free(tf->name);
	free(tf);
	fcft_release();
}

const char *
text_font_name(const TextFont *tf)
{
	return tf ? tf->name : NULL;
}

int
titlebar_font_load(const char *name)
{
	TextFont *tf;

	if (!name || !*name)
		return -1;
	if (deffont && deffont->name && !strcmp(deffont->name, name))
		return 0;
	if (!(tf = text_font_open(name)))
		return -1;
	text_font_close(deffont);	/* keeps the old font alive until now */
	deffont = tf;
	return 0;
}

void
titlebar_font_unload(void)
{
	text_font_close(deffont);
	deffont = NULL;
}

int
titlebar_font_ready(void)
{
	return deffont != NULL;
}

/* Decode one UTF-8 sequence and advance *p; invalid input yields U+FFFD. */
static uint32_t
utf8_next(const char **p)
{
	const unsigned char *s = (const unsigned char *)*p;
	uint32_t cp;
	int n, i;

	if (s[0] < 0x80) {
		*p += 1;
		return s[0];
	} else if ((s[0] & 0xe0) == 0xc0) {
		cp = s[0] & 0x1f; n = 2;
	} else if ((s[0] & 0xf0) == 0xe0) {
		cp = s[0] & 0x0f; n = 3;
	} else if ((s[0] & 0xf8) == 0xf0) {
		cp = s[0] & 0x07; n = 4;
	} else {
		*p += 1;
		return 0xfffd;
	}
	for (i = 1; i < n; i++) {
		if ((s[i] & 0xc0) != 0x80) {
			*p += i;
			return 0xfffd;
		}
		cp = (cp << 6) | (s[i] & 0x3f);
	}
	*p += n;
	return cp > 0x10ffff ? 0xfffd : cp;
}

/* Rasterise every glyph of the title and lay it out on one line.  Returns the
 * number of cells (the array is malloc'ed, *total gets the full pen advance). */
static size_t
layout(struct fcft_font *font, const char *utf8, Cell **out, long *total)
{
	size_t cap = strlen(utf8) + 1, n = 0;
	Cell *cells = calloc(cap, sizeof(*cells));
	long x = 0, kx;
	uint32_t prev = 0, cp;

	if (!cells)
		return 0;
	while (*utf8 && n < cap) {
		cp = utf8_next(&utf8);
		if (cp < 0x20 || cp == 0x7f)	/* newlines, tabs ... */
			cp = ' ';
		if (prev && fcft_kerning(font, prev, cp, &kx, NULL))
			x += kx;
		cells[n].g = fcft_rasterize_char_utf32(font, cp, FCFT_SUBPIXEL_NONE);
		cells[n].x = x;
		if (cells[n].g)
			x += cells[n].g->advance.x;
		prev = cp;
		n++;
	}
	*out = cells;
	*total = x;
	return n;
}

static void
draw_glyph(pixman_image_t *dst, pixman_image_t *solid,
		const struct fcft_glyph *g, long x, int baseline)
{
	if (!g || !g->pix)
		return;
	if (pixman_image_get_format(g->pix) == PIXMAN_a8r8g8b8)	/* colour glyph */
		pixman_image_composite32(PIXMAN_OP_OVER, g->pix, NULL, dst,
				0, 0, 0, 0, (int)x + g->x, baseline - g->y, g->width, g->height);
	else
		pixman_image_composite32(PIXMAN_OP_OVER, solid, g->pix, dst,
				0, 0, 0, 0, (int)x + g->x, baseline - g->y, g->width, g->height);
}

static uint16_t
to16(float v)
{
	if (v < 0.0f) v = 0.0f;
	if (v > 1.0f) v = 1.0f;
	return (uint16_t)(v * 65535.0f + 0.5f);
}

int
text_font_width(TextFont *tf, const char *utf8)
{
	Cell *cells = NULL;
	long total = 0;

	if (!tf || !utf8 || !*utf8)
		return 0;
	layout(tf->font, utf8, &cells, &total);
	free(cells);
	return (int)total;
}

uint32_t *
text_font_render(TextFont *tf, const char *utf8, int max_w, int height,
		const float color[4], int *out_w, int *natural_w)
{
	struct fcft_font *font = tf ? tf->font : NULL;
	Cell *cells = NULL;
	long total = 0, ell_w = 0, width;
	size_t n, keep, i;
	const struct fcft_glyph *ell = NULL;
	uint32_t *pix;
	pixman_image_t *dst, *solid;
	pixman_color_t pc;
	int baseline;

	if (out_w)
		*out_w = 0;
	if (natural_w)
		*natural_w = 0;
	if (!font || !utf8 || !*utf8 || max_w <= 0 || height <= 0)
		return NULL;

	n = layout(font, utf8, &cells, &total);
	if (!n) {
		free(cells);
		return NULL;
	}
	if (natural_w)
		*natural_w = (int)total;

	keep = n;
	width = total;
	if (total > max_w) {
		/* cut the title and finish it with an ellipsis (or "..." when the
		 * font has no U+2026) so it is obvious that text is missing */
		ell = fcft_rasterize_char_utf32(font, 0x2026, FCFT_SUBPIXEL_NONE);
		if (ell) {
			ell_w = ell->advance.x;
		} else {
			const struct fcft_glyph *dot =
				fcft_rasterize_char_utf32(font, '.', FCFT_SUBPIXEL_NONE);
			ell_w = dot ? 3 * dot->advance.x : 0;
		}
		keep = 0;
		for (i = 0; i < n; i++) {
			long advance = cells[i].g ? cells[i].g->advance.x : 0;
			/* Reserve the entire final glyph and the ellipsis. Merely
			 * reserving its starting x can crop the ellipsis away. */
			if (cells[i].x + advance + ell_w > max_w)
				break;
			keep = i + 1;
		}
		width = (keep ? cells[keep - 1].x + (cells[keep - 1].g
				? cells[keep - 1].g->advance.x : 0) : 0) + ell_w;
		if (width > max_w)
			width = max_w;
	}
	if (width <= 0) {
		free(cells);
		return NULL;
	}

	pix = calloc((size_t)width * (size_t)height, sizeof(*pix));
	if (!pix) {
		free(cells);
		return NULL;
	}
	dst = pixman_image_create_bits(PIXMAN_a8r8g8b8, (int)width, height,
			pix, (int)width * 4);

	/* pixman solid fills want premultiplied colour */
	pc.alpha = to16(color[3]);
	pc.red   = (uint16_t)((uint32_t)to16(color[0]) * pc.alpha / 65535u);
	pc.green = (uint16_t)((uint32_t)to16(color[1]) * pc.alpha / 65535u);
	pc.blue  = (uint16_t)((uint32_t)to16(color[2]) * pc.alpha / 65535u);
	solid = pixman_image_create_solid_fill(&pc);

	baseline = (height + font->ascent - font->descent) / 2;

	for (i = 0; i < keep; i++)
		draw_glyph(dst, solid, cells[i].g, cells[i].x, baseline);
	if (keep < n) {
		long x = keep ? cells[keep - 1].x + (cells[keep - 1].g
				? cells[keep - 1].g->advance.x : 0) : 0;
		if (ell) {
			draw_glyph(dst, solid, ell, x, baseline);
		} else {
			const struct fcft_glyph *dot =
				fcft_rasterize_char_utf32(font, '.', FCFT_SUBPIXEL_NONE);
			int k;
			for (k = 0; k < 3 && dot; k++) {
				draw_glyph(dst, solid, dot, x, baseline);
				x += dot->advance.x;
			}
		}
	}

	pixman_image_unref(solid);
	pixman_image_unref(dst);
	free(cells);
	if (out_w)
		*out_w = (int)width;
	return pix;
}

uint32_t *
titlebar_text_render(const char *utf8, int max_w, int height,
		const float color[4], int *out_w, int *natural_w)
{
	return text_font_render(deffont, utf8, max_w, height, color, out_w, natural_w);
}
