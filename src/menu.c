/*
 * Pop-up menu, see menu.h.
 *
 * Layout and behaviour are those of the old wlmenu: cascading panels, each with
 * three nested borders, a titlebar carrying the name of the category and a list
 * of rows.  The panels are rebuilt from scratch whenever something they show
 * changes (selection, scroll, position, titlebar state); a panel whose state is
 * the same as when it was last drawn is left alone.
 */
#include <ctype.h>
#include <dirent.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <wayland-server-core.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>
#include <wlr/util/log.h>

#include "luaconfig.h"
#include "menu.h"
#include "titlebar_text.h"
#include "util.h"

#define MAX_DEPTH 8
#define PAD       6   /* inside the panel, around the rows */
#define TEXT_PAD  12  /* between the row edge and its text */
#define ARROW_W   22  /* room for the "opens a category" arrow */
#define SEP_H     9   /* height of a separator row */
#define ARROW_PW  7   /* the arrow bitmap */
#define ARROW_PH  9

#ifndef DRM_FORMAT_ARGB8888
#define DRM_FORMAT_ARGB8888 0x34325241 /* fourcc_code('A', 'R', '2', '4') */
#endif

/* ------------------------------------------------------------------ */
/* data                                                                */
/* ------------------------------------------------------------------ */

typedef struct Menu Menu;

typedef struct {
	char *name, *cmd;
	Menu *sub;
	int terminal, separator, urgent;
	int kill;         /* pick a window with the pointer and close it */
	int apps;         /* submenu was generated from XDG .desktop files */
} Item;

struct Menu {
	Item *items;
	char *title;
	int n, width, urgent;
	int max_rows;     /* non-zero: cap this panel's height to N rows */
	int is_view;      /* shallow filter view: items belong to another Menu */
};

/* an open panel; `focus` below is the one the selection currently lives in */
#define QUERY_MAX 64

typedef struct {
	Menu *menu;              /* menu currently shown (source or filter view) */
	Menu *source;            /* configured menu this panel belongs to */
	Menu *view;              /* generated filtered view, or NULL */
	char query[QUERY_MAX];   /* filter text, empty = show everything */
	int sel, scroll;
	int x, y, w, h;          /* layout coordinates */
	struct wlr_scene_tree *tree;
	struct {                 /* what the scene currently shows */
		Menu *menu;
		int sel, scroll, x, y, w, h, st, valid;
	} drawn;
} Panel;

static const MenuHost *host;
static struct wl_event_source *hover_timer;
static struct wlr_scene_tree *root_tree;

static MenuSettings S;               /* copy of config.menu taken by menu_open() */
/* The borders are the window borders: widths and colours are copied from the
 * compositor settings when the menu opens.  Rings are outer, middle, inner;
 * colour states are MenuTbFocused, MenuTbUnfocused, MenuTbUrgent. */
static int bwid[3];
static float bcol[3][3][4];
static TextFont *font, *tbfont;      /* kept between openings */

static int is_open;
static Menu *root;
static Panel panels[MAX_DEPTH];
static int depth, focus;
static struct wlr_box mon;           /* the monitor the menu is confined to */
static int anchor_x, anchor_y;
static double ptr_x, ptr_y;
static int pending_level = -1, pending_item;
static double scroll_acc;
static uint32_t hold_button;  /* button held to keep the menu open, 0 = none */

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static char *
xstrdup(const char *s)
{
	char *r = strdup(s ? s : "");
	if (!r)
		die("menu: out of memory");
	return r;
}

static int
clamp(int v, int lo, int hi)
{
	return v > hi ? (hi < lo ? lo : hi) : v < lo ? lo : v;
}

/* ------------------------------------------------------------------ */
/* installed applications (XDG desktop entries)                       */
/* ------------------------------------------------------------------ */

typedef struct {
	char *id;       /* desktop file name, for de-duplication */
	char *name;
	char *exec;
	int terminal;
} App;

static char *
trim(char *s)
{
	char *end;

	while (*s && isspace((unsigned char)*s))
		s++;
	end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1]))
		end--;
	*end = '\0';
	return s;
}

static int
is_true(const char *s)
{
	return s && (!strcasecmp(s, "true") || !strcmp(s, "1"));
}

static int
ends_with(const char *s, const char *suffix)
{
	size_t a = strlen(s), b = strlen(suffix);

	return a >= b && !strcmp(s + a - b, suffix);
}

/* Strip desktop-entry field codes: %f, %F, %u, %U, %i, %c, %k and friends.
 * %% becomes a literal %, everything else is kept as-is (including quotes). */
static char *
clean_exec(const char *src)
{
	size_t i = 0, j = 0;
	char *dst = malloc(strlen(src) + 1);

	if (!dst)
		die("menu: out of memory");
	while (src[i]) {
		if (src[i] == '%' && src[i + 1]) {
			char c = src[i + 1];

			if (c == '%') {
				dst[j++] = '%';
				i += 2;
				continue;
			}
			if (strchr("fFuUickdDnNvm", c)) {
				i += 2;
				continue;
			}
		}
		dst[j++] = src[i++];
	}
	while (j > 0 && isspace((unsigned char)dst[j - 1]))
		j--;
	dst[j] = '\0';
	return dst;
}

static int
tryexec_ok(const char *cmd)
{
	char path[4096], *copy, *save, *dir;

	if (!cmd || !*cmd)
		return 1;
	if (strchr(cmd, '/'))
		return access(cmd, X_OK) == 0;
	copy = xstrdup(cmd);
	dir = strtok_r(copy, ":", &save);
	while (dir) {
		snprintf(path, sizeof(path), "%s/%s", dir, cmd);
		if (access(path, X_OK) == 0) {
			free(copy);
			return 1;
		}
		dir = strtok_r(NULL, ":", &save);
	}
	free(copy);
	return 0;
}

static void
apps_add(App **vec, size_t *n, size_t *cap, char *id, char *name,
		char *exec, int terminal)
{
	size_t i;

	for (i = 0; i < *n; i++) {
		if (!strcmp((*vec)[i].id, id)) {
			free(id);
			free(name);
			free(exec);
			return;
		}
	}
	if (*n == *cap) {
		size_t next = *cap ? *cap * 2 : 16;
		App *grown = realloc(*vec, next * sizeof(*grown));

		if (!grown)
			die("menu: out of memory");
		*vec = grown;
		*cap = next;
	}
	(*vec)[*n].id = id;
	(*vec)[*n].name = name;
	(*vec)[*n].exec = exec;
	(*vec)[*n].terminal = terminal;
	(*n)++;
}

static void
read_desktop_file(const char *path, App **vec, size_t *n, size_t *cap)
{
	FILE *fp = fopen(path, "r");
	char *line = NULL, *name = NULL, *exec = NULL, *tryexec = NULL;
	size_t linecap = 0;
	int in_main = 0, skip = 0, terminal = 0;

	if (!fp)
		return;
	while (getline(&line, &linecap, fp) >= 0) {
		char *eq, *key, *val;

		line[strcspn(line, "\r\n")] = '\0';
		if (line[0] == '[') {
			if (in_main)
				break;
			in_main = !strcmp(line, "[Desktop Entry]");
			continue;
		}
		if (!in_main || !*line || line[0] == '#')
			continue;
		eq = strchr(line, '=');
		if (!eq)
			continue;
		*eq = '\0';
		key = trim(line);
		val = trim(eq + 1);
		if (!strcmp(key, "Type") && strcmp(val, "Application"))
			skip = 1;
		else if (!strcmp(key, "Hidden") && is_true(val))
			skip = 1;
		else if (!strcmp(key, "NoDisplay") && is_true(val))
			skip = 1;
		else if (!strcmp(key, "Terminal") && is_true(val))
			terminal = 1;
		else if (!strcmp(key, "Name") && !name)
			name = xstrdup(val);
		else if (!strcmp(key, "Exec") && !exec)
			exec = clean_exec(val);
		else if (!strcmp(key, "TryExec") && !tryexec)
			tryexec = xstrdup(val);
	}
	free(line);
	fclose(fp);

	if (!skip && name && *name && exec && *exec && tryexec_ok(tryexec)) {
		const char *slash = strrchr(path, '/');

		apps_add(vec, n, cap, xstrdup(slash ? slash + 1 : path),
				name, exec, terminal);
	} else {
		free(name);
		free(exec);
	}
	free(tryexec);
}

static void
scan_apps_dir(const char *dir, App **vec, size_t *n, size_t *cap)
{
	char path[4096];
	DIR *dp = opendir(dir);
	struct dirent *de;

	if (!dp)
		return;
	while ((de = readdir(dp))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (!ends_with(de->d_name, ".desktop"))
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
		read_desktop_file(path, vec, n, cap);
	}
	closedir(dp);
}

static void
scan_apps(App **vec, size_t *n, size_t *cap)
{
	const char *xdg = getenv("XDG_DATA_HOME");
	const char *dirs = getenv("XDG_DATA_DIRS");
	char path[4096], *copy, *save, *tok;

	if (xdg && *xdg) {
		snprintf(path, sizeof(path), "%s/applications", xdg);
		scan_apps_dir(path, vec, n, cap);
	} else {
		const char *home = getenv("HOME");

		if (home && *home) {
			snprintf(path, sizeof(path), "%s/.local/share/applications", home);
			scan_apps_dir(path, vec, n, cap);
		}
	}
	if (!dirs || !*dirs)
		dirs = "/usr/local/share:/usr/share";
	copy = xstrdup(dirs);
	tok = strtok_r(copy, ":", &save);
	while (tok) {
		snprintf(path, sizeof(path), "%s/applications", tok);
		scan_apps_dir(path, vec, n, cap);
		tok = strtok_r(NULL, ":", &save);
	}
	free(copy);
}

static int
app_cmp(const void *a, const void *b)
{
	const App *x = a, *y = b;

	return strcasecmp(x->name, y->name);
}

static Menu *
build_apps_menu(const char *title, int max_rows)
{
	App *apps = NULL;
	size_t n = 0, cap = 0, i;
	Menu *m = ecalloc(1, sizeof(*m));

	scan_apps(&apps, &n, &cap);
	qsort(apps, n, sizeof(*apps), app_cmp);

	m->title = xstrdup(title);
	m->max_rows = max_rows;
	m->items = ecalloc(n ? n : 1, sizeof(*m->items));
	for (i = 0; i < n; i++) {
		Item *it = &m->items[m->n++];

		it->name = apps[i].name;
		it->cmd = apps[i].exec;
		it->terminal = apps[i].terminal;
		it->apps = 1;
		free(apps[i].id);
	}
	free(apps);
	if (!m->n) {
		m->items[0].name = xstrdup("(no applications)");
		m->items[0].cmd = xstrdup("true");
		m->n = 1;
	}
	return m;
}

/* ------------------------------------------------------------------ */
/* the menu tree                                                       */
/* ------------------------------------------------------------------ */

static Menu *
build_menu(const MenuCfg *cfg, const char *title, int urgent)
{
	Menu *m = ecalloc(1, sizeof(*m));
	size_t i;

	m->title = xstrdup(title);
	m->urgent = urgent;

	m->items = ecalloc(cfg->nitems ? cfg->nitems : 1, sizeof(*m->items));
	for (i = 0; i < cfg->nitems; i++) {
		const MenuItemCfg *ic = &cfg->items[i];
		Item *it = &m->items[m->n++];
		int rows;

		it->separator = ic->separator;
		if (ic->separator)
			continue;
		it->name = xstrdup(ic->name);
		it->cmd = ic->cmd ? xstrdup(ic->cmd) : NULL;
		it->terminal = ic->terminal;
		it->urgent = ic->urgent;
		it->kill = ic->kill;
		it->apps = ic->apps;
		if (it->apps) {
			rows = ic->apps_max > 0 ? ic->apps_max : S.apps_max;
			it->sub = build_apps_menu(it->name, rows);
			continue;
		}
		if (ic->sub)
			it->sub = build_menu(ic->sub, ic->name, ic->urgent);
	}
	return m;
}

static void
free_menu(Menu *m)
{
	int i;

	if (!m)
		return;
	if (m->is_view) {
		free(m->items);
		free(m->title);
		free(m);
		return;
	}
	for (i = 0; i < m->n; i++) {
		free(m->items[i].name);
		free(m->items[i].cmd);
		free_menu(m->items[i].sub);
	}
	free(m->items);
	free(m->title);
	free(m);
}

/* Case-insensitive substring match (ASCII case folding; UTF-8 bytes pass
 * through unchanged, so exact non-ASCII names still match). */
static int
contains_ci(const char *hay, const char *needle)
{
	const unsigned char *h, *n, *start;

	if (!needle || !*needle)
		return 1;
	for (start = (const unsigned char *)hay; *start; start++) {
		h = start;
		n = (const unsigned char *)needle;
		while (*h && *n && tolower(*h) == tolower(*n)) {
			h++;
			n++;
		}
		if (!*n)
			return 1;
	}
	return 0;
}

/* Build a shallow filtered menu sharing item strings/submenus with src. */
static Menu *
build_filtered_menu(const Menu *src, const char *query)
{
	Menu *m = ecalloc(1, sizeof(*m));
	size_t tlen = strlen(src->title) + strlen(query) + 8;
	int i, count = 0;

	m->is_view = 1;
	m->urgent = src->urgent;
	m->max_rows = src->max_rows;
	m->title = malloc(tlen);
	if (!m->title)
		die("menu: out of memory");
	snprintf(m->title, tlen, "%s  /  %s", src->title, query);

	for (i = 0; i < src->n; i++) {
		Item *it = &src->items[i];

		if (!it->separator && it->name && contains_ci(it->name, query))
			count++;
	}
	m->items = ecalloc(count ? (size_t)count : 1, sizeof(*m->items));
	for (i = 0; i < src->n; i++) {
		Item *it = &src->items[i];

		if (!it->separator && it->name && contains_ci(it->name, query))
			m->items[m->n++] = *it; /* shallow copy on purpose */
	}
	if (!m->n) {
		m->items[0].name = "(no matches)";
		m->n = 1;
	}
	return m;
}

/* ------------------------------------------------------------------ */
/* geometry                                                            */
/* ------------------------------------------------------------------ */

static int
item_h(const Item *it)
{
	return it->separator ? SEP_H : S.row_height;
}

/* the three borders together */
static int
bord(void)
{
	return bwid[0] + bwid[1] + bwid[2];
}

/* from the top of a panel to its first row */
static int
items_top(void)
{
	return bord() + S.titlebar_height + PAD;
}

/* from the bottom of a panel up to its last row */
static int
items_bot(void)
{
	return bord() + PAD;
}

/* y of row i relative to the top of the panel */
static int
item_y(const Panel *p, int i)
{
	int y = items_top(), k;

	for (k = p->scroll; k < i; k++)
		y += item_h(&p->menu->items[k]);
	return y;
}

static void
measure_menu(Menu *m)
{
	int i, w;

	m->width = S.width;
	/* the name of the category has to fit into its titlebar */
	if (S.titlebar_height > 0) {
		w = text_font_width(tbfont, m->title) + 2 * S.titlebar_padding + 2 * bord();
		if (w > m->width)
			m->width = w;
	}
	for (i = 0; i < m->n; i++) {
		Item *it = &m->items[i];

		if (it->separator)
			continue;
		w = text_font_width(font, it->name) + 2 * (PAD + TEXT_PAD) + ARROW_W
			+ 2 * bord();
		if (w > m->width)
			m->width = w;
		if (it->sub)
			measure_menu(it->sub);
	}
}

static void
panel_size(Panel *p)
{
	int h = items_top() + items_bot(), i, cap;

	for (i = 0; i < p->menu->n; i++)
		h += item_h(&p->menu->items[i]);
	if (p->menu->max_rows > 0) {
		cap = items_top() + items_bot() + p->menu->max_rows * S.row_height;
		if (h > cap)
			h = cap;
	}
	p->w = p->menu->width;
	p->h = h > mon.height ? mon.height : h;
}

/* Last scroll position at which the final row still fits. */
static int
max_scroll(const Panel *p)
{
	int i, k, h;

	for (i = p->menu->n - 1; i >= 0; i--) {
		h = items_top() + items_bot();
		for (k = i; k < p->menu->n; k++)
			h += item_h(&p->menu->items[k]);
		if (h <= p->h)
			return i;
	}
	return 0;
}

static void
place_panel(int level)
{
	Panel *p = &panels[level];

	panel_size(p);
	if (level == 0) {
		/* top-left corner at the cursor; when it does not fit, flip inwards */
		p->x = anchor_x;
		p->y = anchor_y;
		if (p->x + p->w > mon.x + mon.width)
			p->x = anchor_x - p->w;
		if (p->y + p->h > mon.y + mon.height)
			p->y = anchor_y - p->h;
	} else {
		Panel *par = &panels[level - 1];

		p->x = par->x + par->w - bord();
		if (p->x + p->w > mon.x + mon.width) /* no room on the right: go left */
			p->x = par->x - p->w + bord();
		/* the first row of the submenu sits next to the chosen category */
		p->y = par->y + item_y(par, par->sel) - items_top();
	}
	p->x = clamp(p->x, mon.x, mon.x + mon.width - p->w);
	p->y = clamp(p->y, mon.y, mon.y + mon.height - p->h);
}

/* scroll so that the selected row is visible */
static void
scroll_to_sel(Panel *p)
{
	if (p->sel < 0)
		return;
	if (p->sel < p->scroll)
		p->scroll = p->sel;
	while (p->scroll < p->sel &&
			item_y(p, p->sel) + item_h(&p->menu->items[p->sel]) + items_bot() > p->h)
		p->scroll++;
	p->scroll = clamp(p->scroll, 0, max_scroll(p));
}

static int
step_item(const Menu *m, int from, int dir)
{
	int i = from, k;

	for (k = 0; k < m->n; k++) {
		i = i < 0 ? (dir > 0 ? 0 : m->n - 1) : (i + dir + m->n) % m->n;
		if (!m->items[i].separator)
			return i;
	}
	return -1;
}

static void
open_sub(int level, int select_first)
{
	Panel *p = &panels[level], *c;

	if (level + 1 >= MAX_DEPTH || p->sel < 0 || !p->menu->items[p->sel].sub)
		return;
	c = &panels[level + 1];
	if (c->view) {
		free_menu(c->view);
		c->view = NULL;
	}
	c->query[0] = '\0';
	c->source = p->menu->items[p->sel].sub;
	c->menu = c->source;
	c->scroll = 0;
	c->sel = select_first ? step_item(c->menu, -1, 1) : -1;
	depth = level + 2;
	place_panel(level + 1);
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */
/* ------------------------------------------------------------------ */

typedef struct {
	struct wlr_buffer base;
	uint32_t *data; /* premultiplied ARGB8888 */
} MenuBuffer;

static void
menubuf_destroy(struct wlr_buffer *wbuf)
{
	MenuBuffer *mb = wl_container_of(wbuf, mb, base);

	free(mb->data);
	free(mb);
}

static bool
menubuf_begin_access(struct wlr_buffer *wbuf, uint32_t flags,
		void **data, uint32_t *format, size_t *stride)
{
	MenuBuffer *mb = wl_container_of(wbuf, mb, base);

	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
		return false;
	*data = mb->data;
	*format = DRM_FORMAT_ARGB8888;
	*stride = (size_t)wbuf->width * 4;
	return true;
}

static void
menubuf_end_access(struct wlr_buffer *wbuf)
{
	(void)wbuf;
}

static const struct wlr_buffer_impl menubuf_impl = {
	.destroy = menubuf_destroy,
	.begin_data_ptr_access = menubuf_begin_access,
	.end_data_ptr_access = menubuf_end_access,
};

/* put pixels (ownership passes on) into the scene at (x, y) */
static void
put_pixels(struct wlr_scene_tree *t, uint32_t *px, int w, int h, int x, int y)
{
	MenuBuffer *mb;
	struct wlr_scene_buffer *sb;

	mb = ecalloc(1, sizeof(*mb));
	wlr_buffer_init(&mb->base, &menubuf_impl, w, h);
	mb->data = px;
	sb = wlr_scene_buffer_create(t, NULL);
	if (!sb) {
		wlr_buffer_drop(&mb->base);
		return;
	}
	wlr_scene_buffer_set_buffer(sb, &mb->base);
	wlr_buffer_drop(&mb->base); /* the scene buffer keeps its own reference */
	wlr_scene_node_set_position(&sb->node, x, y);
}

static void
draw_rect(struct wlr_scene_tree *t, int x, int y, int w, int h, const float color[4])
{
	struct wlr_scene_rect *r;

	if (w <= 0 || h <= 0)
		return;
	if ((r = wlr_scene_rect_create(t, w, h, color)))
		wlr_scene_node_set_position(&r->node, x, y);
}

/* text vertically centred in a band of height h; cut with "..." at max_w */
static void
draw_text(struct wlr_scene_tree *t, TextFont *f, const char *s, int x, int y,
		int max_w, int h, const float color[4])
{
	uint32_t *px;
	int w;

	if (!s || !*s || !f)
		return;
	if ((px = text_font_render(f, s, max_w, h, color, &w, NULL)))
		put_pixels(t, px, w, h, x, y);
}

/* the ">" that marks a category */
static void
draw_arrow(struct wlr_scene_tree *t, int x, int y, const float color[4])
{
	uint32_t *px = calloc((size_t)ARROW_PW * ARROW_PH, sizeof(*px));
	uint32_t c;
	int dy, k;

	if (!px)
		return;
	c = 0xff000000u | ((uint32_t)(color[0] * 255.0f + 0.5f) << 16)
		| ((uint32_t)(color[1] * 255.0f + 0.5f) << 8)
		| (uint32_t)(color[2] * 255.0f + 0.5f);
	for (dy = -4; dy <= 4; dy++) {
		int ax = 4 - (dy < 0 ? -dy : dy);

		for (k = 0; k < 2; k++)
			px[(dy + 4) * ARROW_PW + ax + k] = c;
	}
	put_pixels(t, px, ARROW_PW, ARROW_PH, x, y);
}

/* a frame of the given thickness, `off` px in from the panel edge; four rects,
 * as on windows, so a translucent colour does not stack on the ring below */
static void
draw_ring(struct wlr_scene_tree *t, int off, int th, int w, int h,
		const float color[4])
{
	if (th <= 0)
		return;
	draw_rect(t, off, off, w - 2 * off, th, color);
	draw_rect(t, off, h - off - th, w - 2 * off, th, color);
	draw_rect(t, off, off + th, th, h - 2 * off - 2 * th, color);
	draw_rect(t, w - off - th, off + th, th, h - 2 * off - 2 * th, color);
}

static int
panel_state(int idx)
{
	return panels[idx].menu->urgent ? MenuTbUrgent
		: idx == focus ? MenuTbFocused : MenuTbUnfocused;
}

static void
render_panel(int idx)
{
	Panel *p = &panels[idx];
	struct wlr_scene_tree *t;
	struct wlr_scene_node *node, *tmp;
	int B = bord(), hx = B + PAD;
	int st = panel_state(idx), k, i, y;

	if (p->drawn.valid && p->drawn.menu == p->menu && p->drawn.sel == p->sel
			&& p->drawn.scroll == p->scroll && p->drawn.x == p->x
			&& p->drawn.y == p->y && p->drawn.w == p->w && p->drawn.h == p->h
			&& p->drawn.st == st)
		return;
	p->drawn.menu = p->menu;
	p->drawn.sel = p->sel;
	p->drawn.scroll = p->scroll;
	p->drawn.x = p->x;
	p->drawn.y = p->y;
	p->drawn.w = p->w;
	p->drawn.h = p->h;
	p->drawn.st = st;
	p->drawn.valid = 1;

	if (!p->tree && !(p->tree = wlr_scene_tree_create(root_tree)))
		return;
	t = p->tree;
	wl_list_for_each_safe(node, tmp, &t->children, link)
		wlr_scene_node_destroy(node);
	wlr_scene_node_set_position(&t->node, p->x, p->y);

	/* background first, then the three rings outside in, as on windows */
	draw_rect(t, B, B, p->w - 2 * B, p->h - 2 * B, S.background);
	for (k = 0, y = 0; k < 3; y += bwid[k++])
		draw_ring(t, y, bwid[k], p->w, p->h, bcol[st][k]);

	/* titlebar: focused for the active panel, urgent for urgent categories */
	if (S.titlebar_height > 0) {
		draw_rect(t, B, B, p->w - 2 * B, S.titlebar_height, S.titlebar_color[st]);
		draw_text(t, tbfont, p->menu->title, B + S.titlebar_padding, B,
				p->w - 2 * B - 2 * S.titlebar_padding, S.titlebar_height,
				S.titlebar_text_color[st]);
	}

	/* only rows that fit completely are drawn */
	y = items_top();
	for (i = p->scroll; i < p->menu->n; i++) {
		Item *it = &p->menu->items[i];
		int h = item_h(it);

		if (y + h + items_bot() > p->h)
			break;
		if (it->separator) {
			draw_rect(t, hx + 4, y + h / 2, p->w - 2 * hx - 8, 1, S.separator);
		} else {
			int selected = i == p->sel;
			const float *fg = selected ? S.selected_text : S.text;

			if (selected)
				draw_rect(t, hx, y, p->w - 2 * hx, h, S.selected_background);
			draw_text(t, font, it->name, hx + TEXT_PAD, y,
					p->w - 2 * (hx + TEXT_PAD) - ARROW_W, h, fg);
			if (it->sub)
				draw_arrow(t, p->w - hx - 14, y + h / 2 - 4, fg);
		}
		y += h;
	}
}

static void
redraw(void)
{
	int i;

	for (i = 0; i < depth; i++)
		render_panel(i);
	for (; i < MAX_DEPTH; i++) {
		if (panels[i].tree) {
			wlr_scene_node_destroy(&panels[i].tree->node);
			panels[i].tree = NULL;
		}
		panels[i].drawn.valid = 0;
	}
}

static void
invalidate(void)
{
	int i;

	for (i = 0; i < MAX_DEPTH; i++)
		panels[i].drawn.valid = 0;
}

/* Rebuild the focused panel's view from its query and update geometry. */
static void
panel_refilter(int level)
{
	Panel *p = &panels[level];

	if (p->view) {
		free_menu(p->view);
		p->view = NULL;
	}
	p->menu = p->source;
	if (p->query[0]) {
		p->view = build_filtered_menu(p->source, p->query);
		measure_menu(p->view);
		p->menu = p->view;
	}
	p->drawn.valid = 0;
	p->sel = step_item(p->menu, -1, 1);
	p->scroll = 0;
	depth = level + 1;
	place_panel(level);
	scroll_to_sel(p);
	redraw();
}

static void
panel_backspace(Panel *p)
{
	size_t len = strlen(p->query);

	while (len > 0 && ((unsigned char)p->query[len - 1] & 0xc0) == 0x80)
		len--;
	if (len > 0)
		len--;
	p->query[len] = '\0';
}

/* ------------------------------------------------------------------ */
/* actions                                                             */
/* ------------------------------------------------------------------ */

static void
teardown(void)
{
	int i;

	pending_level = -1;
	if (hover_timer)
		wl_event_source_timer_update(hover_timer, 0);
	for (i = 0; i < MAX_DEPTH; i++) {
		if (panels[i].tree)
			wlr_scene_node_destroy(&panels[i].tree->node);
		free_menu(panels[i].view);
		memset(&panels[i], 0, sizeof(panels[i]));
	}
	free_menu(root);
	root = NULL;
	depth = focus = 0;
	scroll_acc = 0;
	hold_button = 0;
	is_open = 0;
}

void
menu_close(void)
{
	if (!is_open)
		return;
	teardown();
	if (host && host->closed)
		host->closed();
}

/* Single-quote a string for /bin/sh. */
static char *
shell_quote(const char *s)
{
	const char *p;
	char *out, *q;
	size_t len = 2;

	for (p = s; *p; p++)
		len += (*p == '\'') ? 4 : 1;
	out = malloc(len + 1);
	if (!out)
		die("menu: out of memory");
	q = out;
	*q++ = '\'';
	for (p = s; *p; p++) {
		if (*p == '\'') {
			memcpy(q, "'\\''", 4);
			q += 4;
		} else {
			*q++ = *p;
		}
	}
	*q++ = '\'';
	*q = '\0';
	return out;
}

static void
launch_item(const Item *it)
{
	char *cmd;
	size_t len;

	if (it->terminal) {
		char *quoted = shell_quote(it->cmd);

		/* terminal -e sh -c '<cmd>': the command may contain spaces,
		 * metacharacters, redirections or ~.  Foot takes everything after
		 * -e as argv, so the shell string has to survive its own quoting. */
		len = strlen(S.terminal) + strlen(quoted) + 16;
		cmd = malloc(len);
		if (!cmd)
			die("menu: out of memory");
		snprintf(cmd, len, "%s -e /bin/sh -c %s", S.terminal, quoted);
		free(quoted);
	} else {
		cmd = xstrdup(it->cmd);
	}
	if (host && host->launch)
		host->launch(cmd);
	free(cmd);
}

static void
activate(void)
{
	Panel *p = &panels[focus];
	Item *it;

	if (p->sel < 0)
		return;
	it = &p->menu->items[p->sel];
	if (it->sub) {
		open_sub(focus, 1);
		if (depth > focus + 1)
			focus++;
	} else if (it->kill) {
		/* the menu goes away first, the pointer is then the host's */
		menu_close();
		if (host && host->pick_window)
			host->pick_window();
	} else if (it->cmd) {
		launch_item(it);
		menu_close();
	}
}

/* ------------------------------------------------------------------ */
/* keyboard                                                            */
/* ------------------------------------------------------------------ */

int
menu_key_repeats(xkb_keysym_t sym)
{
	switch (xkb_keysym_to_lower(sym)) {
	case XKB_KEY_Up:
	case XKB_KEY_Down:
	case XKB_KEY_Tab:
	case XKB_KEY_ISO_Left_Tab:
	case XKB_KEY_BackSpace:
		return 1;
	}
	return 0;
}

int
menu_key(xkb_keysym_t sym)
{
	Panel *p;

	if (!is_open)
		return 0;
	p = &panels[focus];
	pending_level = -1;

	switch (xkb_keysym_to_lower(sym)) {
	case XKB_KEY_Up:
	case XKB_KEY_ISO_Left_Tab:
		p->sel = step_item(p->menu, p->sel, -1);
		depth = focus + 1;
		break;
	case XKB_KEY_Down:
	case XKB_KEY_Tab:
		p->sel = step_item(p->menu, p->sel, 1);
		depth = focus + 1;
		break;
	case XKB_KEY_Right:
		if (p->sel >= 0 && p->menu->items[p->sel].sub)
			activate();
		break;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		activate();
		break;
	case XKB_KEY_Left:
		if (focus > 0)
			depth = focus--;
		break;
	case XKB_KEY_BackSpace:
		if (p->query[0]) {
			panel_backspace(p);
			panel_refilter(focus);
			return 1;
		}
		if (focus > 0)
			depth = focus--;
		break;
	case XKB_KEY_Escape:
		if (p->query[0]) {
			p->query[0] = '\0';
			panel_refilter(focus);
			return 1;
		}
		if (depth > focus + 1)
			depth = focus + 1;
		else if (focus > 0)
			depth = focus--;
		else
			menu_close();
		break;
	default:
		return 0;
	}
	if (!is_open)
		return 1;
	scroll_to_sel(&panels[focus]);
	redraw();
	return 1;
}

/* Insert printable UTF-8 text (from the keyboard layout) into the filter. */
int
menu_text(const char *text)
{
	Panel *p;
	size_t cur, len;
	const unsigned char *s;

	if (!is_open || !text || !*text)
		return 0;
	for (s = (const unsigned char *)text; *s; s++)
		if (*s < 0x20 || *s == 0x7f)
			return 0;
	p = &panels[focus];
	len = strlen(text);
	cur = strlen(p->query);
	if (cur + len >= sizeof(p->query))
		return 1; /* consume the key, buffer is full */
	memcpy(p->query + cur, text, len + 1);
	pending_level = -1;
	panel_refilter(focus);
	return 1;
}

/* ------------------------------------------------------------------ */
/* pointer                                                             */
/* ------------------------------------------------------------------ */

/* panel and row under the pointer; -1 when outside every panel */
static int
hit(int *item)
{
	int l;

	*item = -1;
	for (l = depth - 1; l >= 0; l--) {
		Panel *p = &panels[l];
		int y, i;

		if (ptr_x < p->x || ptr_x >= p->x + p->w || ptr_y < p->y
				|| ptr_y >= p->y + p->h)
			continue;
		y = p->y + items_top();
		for (i = p->scroll; i < p->menu->n; i++) {
			int h = item_h(&p->menu->items[i]);

			if (y + h > p->y + p->h - items_bot())
				break; /* not shown */
			if (ptr_y >= y && ptr_y < y + h) {
				if (!p->menu->items[i].separator)
					*item = i;
				break;
			}
			y += h;
		}
		return l;
	}
	return -1;
}

static void
hover(void)
{
	int item, level = hit(&item), l, i;

	if (level < 0 || item < 0)
		return;
	if (level == focus && panels[level].sel == item)
		return;

	/* the pointer reached a submenu: its parent categories light up again */
	for (l = 0; l < level; l++) {
		Menu *child = panels[l + 1].menu;

		for (i = 0; i < panels[l].menu->n; i++)
			if (panels[l].menu->items[i].sub == child)
				panels[l].sel = i;
	}

	focus = level;
	panels[level].sel = item;

	/* delay, so that a submenu does not close while the pointer cuts across */
	pending_level = level;
	pending_item = item;
	if (hover_timer)
		wl_event_source_timer_update(hover_timer,
				S.hover_delay > 0 ? S.hover_delay : 1);
	redraw();
}

static int
hover_cb(void *data)
{
	int l = pending_level;
	Item *it;

	(void)data;
	pending_level = -1;
	if (!is_open || l < 0 || l >= depth || panels[l].sel != pending_item)
		return 0;
	it = &panels[l].menu->items[panels[l].sel];
	if (it->sub && depth > l + 1 && panels[l + 1].menu == it->sub)
		return 0; /* already open: do not collapse it together with the selection */
	depth = l + 1;
	open_sub(l, 0);
	redraw();
	return 0;
}

void
menu_motion(double x, double y)
{
	if (!is_open)
		return;
	ptr_x = x;
	ptr_y = y;
	hover();
}

void
menu_button(uint32_t button, int pressed)
{
	int item, level;

	if (!is_open)
		return;

	/* Held-open menu: the press already opened it, the release picks the
	 * row under the pointer.  Other buttons are ignored so the pointer can
	 * sweep across submenus without accidentally activating anything. */
	if (hold_button) {
		if (button != hold_button || pressed)
			return;
		level = hit(&item);
		if (level < 0 || item < 0) { /* released beside a row: dismiss */
			menu_close();
			return;
		}
		focus = level;
		panels[level].sel = item;
		pending_level = -1;
		if (hover_timer)
			wl_event_source_timer_update(hover_timer, 0);
		depth = level + 1;
		activate();
		if (is_open)
			redraw();
		return;
	}

	/* Menu opened from a key: keep the old click-to-activate behaviour. */
	if (!pressed)
		return;
	level = hit(&item);
	if (level < 0) { /* a click beside the menu closes it */
		menu_close();
		return;
	}
	if (button != BTN_LEFT || item < 0)
		return;
	hover();
	focus = level;
	panels[level].sel = item;
	pending_level = -1;
	depth = level + 1;
	activate();
	if (is_open)
		redraw();
}

void
menu_set_hold(uint32_t button)
{
	hold_button = button;
}

void
menu_axis(double delta)
{
	int item, level, last, dir = 0, mscroll;
	Panel *pn;

	if (!is_open)
		return;
	/* a wheel click is 15 units; touchpads send many small ones */
	scroll_acc += delta;
	if (scroll_acc >= 10.0) {
		dir = 1;
		scroll_acc = 0;
	} else if (scroll_acc <= -10.0) {
		dir = -1;
		scroll_acc = 0;
	} else {
		return;
	}

	level = hit(&item);
	if (level < 0)
		return;
	pn = &panels[level];
	last = pn->menu->n - 1;
	mscroll = max_scroll(pn);
	if (dir > 0 && pn->scroll < mscroll && last >= 0
			&& item_y(pn, last) + item_h(&pn->menu->items[last])
			+ items_bot() > pn->h)
		pn->scroll++;
	else if (dir < 0 && pn->scroll > 0)
		pn->scroll--;
	else
		return;
	pn->scroll = clamp(pn->scroll, 0, mscroll);
	depth = level + 1;
	focus = level;
	pn->sel = -1;
	pending_level = -1;
	redraw();
}

/* ------------------------------------------------------------------ */
/* opening, setup                                                      */
/* ------------------------------------------------------------------ */

static int
ensure_fonts(void)
{
	const char *tbname;

	if (!font || strcmp(text_font_name(font), S.font)) {
		TextFont *f = text_font_open(S.font);

		if (!f) {
			wlr_log(WLR_ERROR, "menu: cannot load font \"%s\"", S.font);
			if (!font)
				return -1;
		} else {
			text_font_close(font);
			font = f;
		}
	}
	if (S.titlebar_height <= 0)
		return 0;
	tbname = S.titlebar_font ? S.titlebar_font : S.font;
	if (!tbfont || strcmp(text_font_name(tbfont), tbname)) {
		TextFont *f = text_font_open(tbname);

		if (f) {
			text_font_close(tbfont);
			tbfont = f;
		} else {
			wlr_log(WLR_ERROR, "menu: cannot load titlebar font \"%s\"", tbname);
			if (!tbfont)
				tbfont = text_font_open(S.font); /* the row font will do */
			if (!tbfont)
				return -1;
		}
	}
	return 0;
}

void
menu_open(int x, int y, const struct wlr_box *mbox)
{
	if (is_open)
		menu_close();
	hold_button = 0;
	if (!root_tree || !config.menu.root) {
		wlr_log(WLR_ERROR, "menu: nothing to show, add a `menu = { items = {...} }` "
				"table to config.lua");
		return;
	}
	S = config.menu;
	if (ensure_fonts() != 0)
		return;

	mon = *mbox;
	anchor_x = x;
	anchor_y = y;
	ptr_x = x;
	ptr_y = y;

	bwid[0] = (int)config.outerborderpx;
	bwid[1] = (int)config.middleborderpx;
	bwid[2] = (int)config.innerborderpx;
	memcpy(bcol[MenuTbFocused][0], config.focused_outer_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbFocused][1], config.focused_middle_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbFocused][2], config.focused_inner_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUnfocused][0], config.unfocused_outer_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUnfocused][1], config.unfocused_middle_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUnfocused][2], config.unfocused_inner_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUrgent][0], config.urgent_outer_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUrgent][1], config.urgent_middle_border_color, sizeof(bcol[0][0]));
	memcpy(bcol[MenuTbUrgent][2], config.urgent_inner_border_color, sizeof(bcol[0][0]));

	root = build_menu(S.root, S.title, 0);
	measure_menu(root);

	panels[0].source = root;
	panels[0].menu = root;
	panels[0].view = NULL;
	panels[0].query[0] = '\0';
	panels[0].sel = -1;
	depth = 1;
	focus = 0;
	place_panel(0);
	scroll_to_sel(&panels[0]);

	is_open = 1;
	invalidate();
	wlr_scene_node_raise_to_top(&root_tree->node);
	redraw();
}

int
menu_is_open(void)
{
	return is_open;
}

void
menu_init(struct wl_event_loop *loop, struct wlr_scene_tree *parent,
		const MenuHost *h)
{
	host = h;
	root_tree = wlr_scene_tree_create(parent);
	hover_timer = wl_event_loop_add_timer(loop, hover_cb, NULL);
}

void
menu_finish(void)
{
	if (is_open)
		teardown();
	if (hover_timer) {
		wl_event_source_remove(hover_timer);
		hover_timer = NULL;
	}
	text_font_close(font);
	text_font_close(tbfont);
	font = tbfont = NULL;
	root_tree = NULL;
}
