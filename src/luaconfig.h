/*
 * Runtime configuration for eve, loaded from config.lua.
 *
 * Everything that used to live in config.h is described by the Config
 * structure below and parsed from Lua at startup.  config_reload() reparses
 * the file and swaps in the new values, so most settings can be changed
 * without recompiling or restarting the compositor.
 */
#ifndef EVE_LUACONFIG_H
#define EVE_LUACONFIG_H

#include <stddef.h>
#include <stdint.h>

#include <libinput.h>
#include <wayland-server-protocol.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

typedef union {
	int i;
	uint32_t ui;
	float f;
	const void *v;
} Arg;

/* cursor mode */
enum { CurNormal, CurPressed, CurMove, CurResize, CurSpawnRegion };
/* click target */
enum { ClkClient, ClkLayerShell, ClkRoot };

typedef struct {
	unsigned int click;
	unsigned int mod;
	unsigned int button;
	void (*func)(const Arg *);
	Arg arg;
} Button;

typedef struct {
	uint32_t mod;
	xkb_keysym_t keysym;
	void (*func)(const Arg *);
	Arg arg;
} Key;

typedef struct {
	const char *id;
	const char *title;
	uint32_t tags;
	int monitor;
} Rule;

typedef struct {
	const char *name;
	float scale;
	enum wl_output_transform rr;
	int x, y;
	int resx, resy;
	float rate;
	int mode;
	int adaptive;
} MonitorRule;

typedef struct {
	uint32_t button;
	uint32_t state;
	void (*func)(const Arg *);
	Arg arg;
} TabletButton;

typedef struct {
	uint32_t button;
	uint32_t state;
	void (*func)(const Arg *);
	Arg arg;
} TabletPadButton;

/* pop-up menu (the former wlmenu), described by the global table `menu` */
typedef struct MenuCfg MenuCfg;

typedef struct {
	const char *name;
	const char *cmd;
	MenuCfg *sub;       /* category: its items */
	int kill;           /* pick a window with the pointer and close it */
	int terminal;       /* run cmd inside the configured terminal */
	int separator;
	int urgent;         /* category titlebar uses the urgent colours */
	int apps;           /* generate a submenu of installed XDG applications */
	int apps_max;       /* per-item override of menu.apps_max, 0 = use global */
} MenuItemCfg;

struct MenuCfg {
	MenuItemCfg *items;
	size_t nitems;
};

enum { MenuTbFocused, MenuTbUnfocused, MenuTbUrgent };
enum { TitlebarFull, TitlebarTab };

typedef struct {
	MenuCfg *root;      /* NULL: no menu configured */
	char *font;
	char *titlebar_font;
	char *terminal;
	char *title;        /* titlebar text of the root panel */
	int width;          /* minimum panel width */
	int row_height;
	int hover_delay;    /* ms before a category opens under the mouse */
	int apps_max;       /* visible rows in a generated "apps" submenu */
	int titlebar_height;
	int titlebar_padding;
	float background[4], text[4], selected_background[4], selected_text[4];
	float separator[4];
	/* the three borders and their colours are those of the windows
	 * (outerborderpx, focused_outer_border_color, ...) */
	float titlebar_color[3][4];    /* MenuTb* */
	float titlebar_text_color[3][4];
} MenuSettings;

typedef struct {
	/* autostart: shell commands run once after the Wayland socket is ready */
	char **autostart;
	size_t n_autostart;

	/* appearance */
	int tabletmaptosurface;
	int sloppyfocus;
	int bypass_surface_visibility;

	/* zoom */
	double zoommin;
	double zoommax;
	int animatezoom;
	double zoomduration;
	char *zoombezier;
	int movecanvasmouse_multiplier_is_affected_by_zoom;
	int zoom_in_towards_cursor;
	int zoom_out_towards_cursor;

	/* animation: smooth pan to the focused window, inertia */
	int animatepan;
	double panduration;
	char *panbezier;
	char *cursortheme;
	int cursorsize;
	int animateclose;
	double closeduration;
	double closescale;
	double closefade;
	char *closebezier;
	int inertia;
	int inertiacanvas;
	double inertiafriction;
	double inertialaunch;
	double inertiastop;
	double inertiamaxspeed;
	double dragsmooth; /* seconds a dragged window lags behind the pointer (0 = off) */
	double resizesmooth; /* seconds a window lags behind the pointer while resizing (0 = off) */
	double canvassmooth; /* same for dragging the canvas (0 = off) */
	double snaprelease; /* screen px the pointer must move away from a snap to unstick the window */

	/* spawn region */
	int spawnregion_style;
	float spawnregion_color[4];
	unsigned int spawnregion_innerborderpx;
	unsigned int spawnregion_outerborderpx;
	float spawnregion_inner_border_color[4];
	float spawnregion_outer_border_color[4];

	/* colors */
	float rootcolor[4];
	float fullscreen_bg[4];

	/* inner border */
	unsigned int innerborderpx;
	float focused_inner_border_color[4];
	float urgent_inner_border_color[4];
	float unfocused_inner_border_color[4];

	/* middle border (between outer and inner) */
	unsigned int middleborderpx;
	float focused_middle_border_color[4];
	float urgent_middle_border_color[4];
	float unfocused_middle_border_color[4];

	/* outer border */
	unsigned int outerborderpx;
	float focused_outer_border_color[4];
	float urgent_outer_border_color[4];
	float unfocused_outer_border_color[4];

	/* titlebar */
	int titlebar_style;                /* TitlebarFull or TitlebarTab */
	unsigned int titlebar_height;       /* 0 = no titlebars */
	unsigned int titlebar_padding;      /* px between the left edge and the title */
	char *titlebar_font;                /* fontconfig name, e.g. "monospace:size=10" */
	float focused_titlebar_color[4];
	float unfocused_titlebar_color[4];
	float urgent_titlebar_color[4];
	float focused_titlebar_text_color[4];
	float unfocused_titlebar_text_color[4];
	float urgent_titlebar_text_color[4];

	/* pop-up menu */
	MenuSettings menu;

	/* tablet */
	double tablet_area[4];

	/* tags */
	unsigned int tagcount;

	/* logging */
	enum wlr_log_importance log_level;

	/* window placement */
	int center_new_windows;
	int snap_gap;               /* px left between magnetically snapped windows */

	/* rules and monitors */
	Rule *rules;
	size_t nrules;
	MonitorRule *monrules;
	size_t nmonrules;

	/* keyboard */
	struct xkb_rule_names xkb_rules;
	int repeat_rate;
	int repeat_delay;

	/* trackpad */
	int tap_to_click;
	int tap_and_drag;
	int drag_lock;
	int natural_scrolling;
	int disable_while_typing;
	int left_handed;
	int middle_button_emulation;
	enum libinput_config_scroll_method scroll_method;
	enum libinput_config_click_method click_method;
	uint32_t send_events_mode;
	enum libinput_config_accel_profile accel_profile;
	double accel_speed;
	enum libinput_config_tap_button_map button_map;

	/* modifiers */
	uint32_t modkey;
	uint32_t alt_modkey;

	/* bindings */
	Key *keys;
	size_t nkeys;
	Button *buttons;
	size_t nbuttons;
	TabletButton *tabletbuttons;
	size_t ntabletbuttons;
	TabletPadButton *tabletpadbuttons;
	size_t ntabletpadbuttons;

	/* bookkeeping for strings/arrays owned by this configuration */
	void **owned;
	size_t nowned;
	size_t capowned;
} Config;

extern Config config;

typedef struct {
	const char *name;
	void (*func)(const Arg *);
} Action;

/* Register the actions that may be named from Lua (spawn, zoom, ...). */
void config_set_actions(const Action *actions, size_t count);

/* Load configuration once.  path may be NULL to use the search order. */
void config_init(const char *path);

/* Reparse the last loaded file.  Returns 0 on success. */
int config_reload(void);

/* Path of the configuration file in use, or NULL if only defaults are used. */
const char *config_path(void);

struct wl_event_loop;

/*
 * Watch the configuration file and every file/directory pulled in with
 * include()/include_dir() via inotify and call on_reload() (debounced) after
 * one has been modified, replaced, recreated or removed.  Editors that save via
 * rename and symlinked configs (dotfile managers) are handled.  on_reload is
 * expected to call config_reload() and apply the result.
 */
void config_watch_start(struct wl_event_loop *loop, void (*on_reload)(void));
void config_watch_stop(void);

#endif /* EVE_LUACONFIG_H */
