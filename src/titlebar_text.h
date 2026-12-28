/*
 * Title text rasteriser for the window titlebars.
 *
 * Deliberately free of any wlroots/loom types: it takes a UTF-8 string and
 * returns a block of premultiplied ARGB8888 pixels (the layout wlr_scene
 * buffers expect on little-endian machines), so loom.c only has to wrap the
 * pixels in a wlr_buffer.  Uses fcft (the font library foot is built on) for
 * glyphs and pixman for compositing, i.e. no new heavy dependencies:
 * pixman is already pulled in by wlroots.
 */
#ifndef EVE_TITLEBAR_TEXT_H
#define EVE_TITLEBAR_TEXT_H

#include <stdint.h>

/* Load (or switch to) the font given as a fontconfig name such as
 * "monospace:size=10".  Keeps the previous font on failure.  Returns 0 on
 * success, -1 on failure. */
int titlebar_font_load(const char *name);

/* Release the font and shut fcft down. */
void titlebar_font_unload(void);

/* Whether a font is currently loaded. */
int titlebar_font_ready(void);

/*
 * Render a title.
 *   utf8       the window title (NULL/"" gives NULL)
 *   max_w      widest the result may be, in pixels; longer titles are cut and
 *              finished with an ellipsis
 *   height     height of the returned buffer; the text is centred vertically
 *   color      r, g, b, a in 0..1, NOT premultiplied
 *   out_w      receives the width of the returned buffer
 *   natural_w  receives the width the whole title would need (may be NULL)
 *
 * Returns a malloc'ed buffer of out_w * height pixels (stride out_w * 4) that
 * the caller owns, or NULL when there is nothing to draw.
 */
uint32_t *titlebar_text_render(const char *utf8, int max_w, int height,
		const float color[4], int *out_w, int *natural_w);

/*
 * Independent font handles, used by the pop-up menu (menu.c), which has its own
 * fonts next to the titlebar one.  They share the rasteriser above.
 */
typedef struct TextFont TextFont;

/* Open a font given as a fontconfig name; NULL on failure. */
TextFont *text_font_open(const char *name);
void text_font_close(TextFont *font);
/* The name the font was opened with. */
const char *text_font_name(const TextFont *font);
/* Width in pixels the whole string needs (0 for NULL/""). */
int text_font_width(TextFont *font, const char *utf8);
/* Same as titlebar_text_render(), for an explicit font. */
uint32_t *text_font_render(TextFont *font, const char *utf8, int max_w, int height,
		const float color[4], int *out_w, int *natural_w);

#endif
