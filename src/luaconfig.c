/*
 * Runtime Lua configuration for eve.
 *
 * config.lua is a plain Lua script that assigns global variables.  The names
 * intentionally mirror the old config.h names so the migration is obvious.
 * The file is parsed once at startup and can be reparsed at runtime with
 * config_reload() (SIGHUP, the reloadconfig key action, or automatically
 * when the file or an included file is saved, see config_watch_start()).
 * Scripts can pull in more files with include(path) or include_dir(dir).
 */

/* The Makefile only asks for POSIX 2008, which hides realpath() in glibc. */
#define _XOPEN_SOURCE 700

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include <linux/input-event-codes.h>
#include <wayland-server-core.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output_layout.h>

#include "luaconfig.h"

#define MAX_TAGCOUNT 31

Config config;

static const Action *g_actions;
static size_t g_nactions;
static char *g_config_path;

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

static void *
own(Config *c, size_t size)
{
	void *p = calloc(1, size);
	if (!p) {
		fprintf(stderr, "eve: out of memory while loading config\n");
		exit(EXIT_FAILURE);
	}
	if (c->nowned == c->capowned) {
		size_t cap = c->capowned ? c->capowned * 2 : 32;
		void **owned = realloc(c->owned, cap * sizeof(*owned));
		if (!owned) {
			fprintf(stderr, "eve: out of memory while loading config\n");
			exit(EXIT_FAILURE);
		}
		c->owned = owned;
		c->capowned = cap;
	}
	c->owned[c->nowned++] = p;
	return p;
}

static char *
own_str(Config *c, const char *s)
{
	char *copy;
	if (!s)
		return NULL;
	copy = own(c, strlen(s) + 1);
	strcpy(copy, s);
	return copy;
}

static void
free_contents(Config *c)
{
	size_t i;
	for (i = 0; i < c->nowned; i++)
		free(c->owned[i]);
	free(c->owned);
	c->owned = NULL;
	c->nowned = 0;
	c->capowned = 0;
}

static void
set_color(float out[4], uint32_t hex)
{
	out[0] = ((hex >> 24) & 0xFF) / 255.0f;
	out[1] = ((hex >> 16) & 0xFF) / 255.0f;
	out[2] = ((hex >> 8) & 0xFF) / 255.0f;
	out[3] = (hex & 0xFF) / 255.0f;
}

static void
(*lookup_action(const char *name))(const Arg *)
{
	size_t i;
	if (!name)
		return NULL;
	for (i = 0; i < g_nactions; i++) {
		if (g_actions[i].name && strcmp(g_actions[i].name, name) == 0)
			return g_actions[i].func;
	}
	return NULL;
}

/* ------------------------------------------------------------------ */
/* small Lua accessors                                                 */
/* ------------------------------------------------------------------ */

static int
global_bool(lua_State *L, const char *name, int def)
{
	int value = def;
	lua_getglobal(L, name);
	if (lua_isboolean(L, -1))
		value = lua_toboolean(L, -1);
	else if (lua_isnumber(L, -1))
		value = lua_tointeger(L, -1) != 0;
	else if (lua_isstring(L, -1)) {
		const char *s = lua_tostring(L, -1);
		if (strcasecmp(s, "true") == 0 || strcmp(s, "1") == 0)
			value = 1;
		else if (strcasecmp(s, "false") == 0 || strcmp(s, "0") == 0)
			value = 0;
	}
	lua_pop(L, 1);
	return value;
}

static int
global_int(lua_State *L, const char *name, int def)
{
	int value = def;
	lua_getglobal(L, name);
	if (lua_isnumber(L, -1))
		value = (int)lua_tointeger(L, -1);
	else if (lua_isboolean(L, -1))
		value = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

static double
global_num(lua_State *L, const char *name, double def)
{
	double value = def;
	lua_getglobal(L, name);
	if (lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

static char *
global_str(Config *c, lua_State *L, const char *name, const char *def)
{
	char *value = NULL;
	lua_getglobal(L, name);
	if (lua_isstring(L, -1))
		value = own_str(c, lua_tostring(L, -1));
	else if (lua_isnil(L, -1) && def)
		value = own_str(c, def);
	lua_pop(L, 1);
	return value;
}

static int
field_int(lua_State *L, int idx, const char *name, int def)
{
	int value = def;
	lua_getfield(L, idx, name);
	if (lua_isnumber(L, -1))
		value = (int)lua_tointeger(L, -1);
	else if (lua_isboolean(L, -1))
		value = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

static double
field_num(lua_State *L, int idx, const char *name, double def)
{
	double value = def;
	lua_getfield(L, idx, name);
	if (lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

static const char *
field_str(lua_State *L, int idx, const char *name)
{
	const char *value = NULL;
	lua_getfield(L, idx, name);
	if (lua_isstring(L, -1))
		value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return value;
}

static char *
field_ownstr(Config *c, lua_State *L, int idx, const char *name)
{
	char *value = NULL;
	lua_getfield(L, idx, name);
	if (lua_isstring(L, -1))
		value = own_str(c, lua_tostring(L, -1));
	lua_pop(L, 1);
	return value;
}

/* ------------------------------------------------------------------ */
/* value parsers                                                       */
/* ------------------------------------------------------------------ */

static int
parse_color(lua_State *L, int idx, float out[4])
{
	if (lua_type(L, idx) == LUA_TSTRING) {
		const char *s = lua_tostring(L, idx);
		char *end;
		unsigned long v;
		size_t len;

		if (s[0] == '#')
			s++;
		else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
			s += 2;
		v = strtoul(s, &end, 16);
		if (end == s)
			return 0;
		len = strlen(s);
		if (len <= 6)
			v = (v << 8) | 0xFF; /* #RRGGBB -> RRGGBBAA */
		set_color(out, (uint32_t)v);
		return 1;
	}
	if (lua_istable(L, idx)) {
		int i;
		for (i = 0; i < 4; i++) {
			lua_rawgeti(L, idx, i + 1);
			if (lua_isnumber(L, -1))
				out[i] = (float)lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		return 1;
	}
	if (lua_isnumber(L, idx)) {
		set_color(out, (uint32_t)lua_tointeger(L, idx));
		return 1;
	}
	return 0;
}

static void
global_color(lua_State *L, const char *name, float out[4])
{
	lua_getglobal(L, name);
	if (!lua_isnil(L, -1))
		parse_color(L, -1, out);
	lua_pop(L, 1);
}

static void
field_color(lua_State *L, int idx, const char *name, float out[4])
{
	lua_getfield(L, idx, name);
	if (!lua_isnil(L, -1) && !parse_color(L, lua_gettop(L), out))
		wlr_log(WLR_ERROR, "config: menu: invalid colour for \"%s\"", name);
	lua_pop(L, 1);
}

static void
global_array4(lua_State *L, const char *name, double out[4])
{
	int i;
	lua_getglobal(L, name);
	if (lua_istable(L, -1)) {
		for (i = 0; i < 4; i++) {
			lua_rawgeti(L, -1, i + 1);
			if (lua_isnumber(L, -1))
				out[i] = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
}

static int
parse_const(const char *s, uint32_t *out)
{
	static const struct {
		const char *name;
		uint32_t value;
	} constants[] = {
		{"CurNormal", CurNormal},
		{"CurPressed", CurPressed},
		{"CurMove", CurMove},
		{"CurResize", CurResize},
		{"CurSpawnRegion", CurSpawnRegion},
		{"ClkClient", ClkClient},
		{"ClkLayerShell", ClkLayerShell},
		{"ClkRoot", ClkRoot},
		{"WLR_DIRECTION_UP", WLR_DIRECTION_UP},
		{"WLR_DIRECTION_DOWN", WLR_DIRECTION_DOWN},
		{"WLR_DIRECTION_LEFT", WLR_DIRECTION_LEFT},
		{"WLR_DIRECTION_RIGHT", WLR_DIRECTION_RIGHT},
		{"WLR_BUTTON_RELEASED", WLR_BUTTON_RELEASED},
		{"WLR_BUTTON_PRESSED", WLR_BUTTON_PRESSED},
		{"WL_OUTPUT_TRANSFORM_NORMAL", WL_OUTPUT_TRANSFORM_NORMAL},
		{"WL_OUTPUT_TRANSFORM_90", WL_OUTPUT_TRANSFORM_90},
		{"WL_OUTPUT_TRANSFORM_180", WL_OUTPUT_TRANSFORM_180},
		{"WL_OUTPUT_TRANSFORM_270", WL_OUTPUT_TRANSFORM_270},
		{"WL_OUTPUT_TRANSFORM_FLIPPED", WL_OUTPUT_TRANSFORM_FLIPPED},
		{"WL_OUTPUT_TRANSFORM_FLIPPED_90", WL_OUTPUT_TRANSFORM_FLIPPED_90},
		{"WL_OUTPUT_TRANSFORM_FLIPPED_180", WL_OUTPUT_TRANSFORM_FLIPPED_180},
		{"WL_OUTPUT_TRANSFORM_FLIPPED_270", WL_OUTPUT_TRANSFORM_FLIPPED_270},
	};
	size_t i;

	if (!s)
		return 0;
	if (strncasecmp(s, "0x", 2) == 0) {
		char *end;
		unsigned long v = strtoul(s, &end, 16);
		if (end != s) {
			*out = (uint32_t)v;
			return 1;
		}
	}
	for (i = 0; i < sizeof(constants) / sizeof(constants[0]); i++) {
		if (strcmp(s, constants[i].name) == 0) {
			*out = constants[i].value;
			return 1;
		}
	}
	return 0;
}

static uint32_t
parse_mods(lua_State *L, int idx)
{
	uint32_t mods = 0;
	char *copy, *token, *save = NULL;

	if (lua_isnumber(L, idx))
		return (uint32_t)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return 0;

	copy = strdup(lua_tostring(L, idx));
	if (!copy)
		return 0;

	for (token = strtok_r(copy, "+ ", &save); token;
			token = strtok_r(NULL, "+ ", &save)) {
		while (isspace((unsigned char)*token))
			token++;
		if (strcasecmp(token, "logo") == 0 || strcasecmp(token, "super") == 0 ||
				strcasecmp(token, "win") == 0 || strcasecmp(token, "mod4") == 0)
			mods |= WLR_MODIFIER_LOGO;
		else if (strcasecmp(token, "alt") == 0 || strcasecmp(token, "mod1") == 0)
			mods |= WLR_MODIFIER_ALT;
		else if (strcasecmp(token, "ctrl") == 0 || strcasecmp(token, "control") == 0)
			mods |= WLR_MODIFIER_CTRL;
		else if (strcasecmp(token, "shift") == 0)
			mods |= WLR_MODIFIER_SHIFT;
		else if (strcasecmp(token, "caps") == 0 || strcasecmp(token, "lock") == 0)
			mods |= WLR_MODIFIER_CAPS;
		else if (strcasecmp(token, "mod2") == 0)
			mods |= WLR_MODIFIER_MOD2;
		else if (strcasecmp(token, "mod3") == 0)
			mods |= WLR_MODIFIER_MOD3;
		else if (strcasecmp(token, "mod5") == 0)
			mods |= WLR_MODIFIER_MOD5;
		else {
			char *end;
			unsigned long v = strtoul(token, &end, 0);
			if (end != token)
				mods |= (uint32_t)v;
		}
	}
	free(copy);
	return mods;
}

static uint32_t
field_mods(lua_State *L, int idx, const char *name)
{
	uint32_t mods = 0;
	lua_getfield(L, idx, name);
	mods = parse_mods(L, lua_gettop(L));
	lua_pop(L, 1);
	return mods;
}

static xkb_keysym_t
parse_keysym(lua_State *L, int idx)
{
	const char *s;
	xkb_keysym_t sym;

	if (lua_type(L, idx) == LUA_TNUMBER)
		return (xkb_keysym_t)lua_tointeger(L, idx);
	if (lua_type(L, idx) != LUA_TSTRING)
		return XKB_KEY_NoSymbol;

	s = lua_tostring(L, idx);
	if (strncasecmp(s, "XKB_KEY_", 8) == 0)
		s += 8;
	sym = xkb_keysym_from_name(s, XKB_KEYSYM_CASE_INSENSITIVE);
	return sym;
}

static xkb_keysym_t
field_keysym(lua_State *L, int idx, const char *name)
{
	xkb_keysym_t sym;
	lua_getfield(L, idx, name);
	sym = parse_keysym(L, lua_gettop(L));
	lua_pop(L, 1);
	return sym;
}

static uint32_t
parse_button(lua_State *L, int idx)
{
	static const struct {
		const char *name;
		uint32_t value;
	} buttons[] = {
		{"SCROLL_UP", 0x14b},
		{"SCROLL_DOWN", 0x14c},
		{"BTN_LEFT", BTN_LEFT},
		{"BTN_RIGHT", BTN_RIGHT},
		{"BTN_MIDDLE", BTN_MIDDLE},
		{"BTN_SIDE", BTN_SIDE},
		{"BTN_EXTRA", BTN_EXTRA},
		{"BTN_FORWARD", BTN_FORWARD},
		{"BTN_BACK", BTN_BACK},
		{"BTN_TASK", BTN_TASK},
		{"BTN_STYLUS", BTN_STYLUS},
		{"BTN_STYLUS2", BTN_STYLUS2},
		{"BTN_TOOL_PEN", BTN_TOOL_PEN},
		{"BTN_TOOL_RUBBER", BTN_TOOL_RUBBER},
		{"BTN_TOOL_BRUSH", BTN_TOOL_BRUSH},
		{"BTN_TOOL_PENCIL", BTN_TOOL_PENCIL},
		{"BTN_TOOL_AIRBRUSH", BTN_TOOL_AIRBRUSH},
		{"BTN_TOOL_MOUSE", BTN_TOOL_MOUSE},
		{"BTN_TOOL_LENS", BTN_TOOL_LENS},
	};
	size_t i;

	if (lua_isnumber(L, idx))
		return (uint32_t)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return 0;
	for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
		if (strcasecmp(lua_tostring(L, idx), buttons[i].name) == 0)
			return buttons[i].value;
	}
	{
		char *end;
		unsigned long v = strtoul(lua_tostring(L, idx), &end, 0);
		if (end != lua_tostring(L, idx))
			return (uint32_t)v;
	}
	return 0;
}

static uint32_t
field_button(lua_State *L, int idx, const char *name)
{
	uint32_t button;
	lua_getfield(L, idx, name);
	button = parse_button(L, lua_gettop(L));
	lua_pop(L, 1);
	return button;
}

static unsigned int
parse_click(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (unsigned int)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return ClkRoot;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "client") == 0 || strcasecmp(s, "ClkClient") == 0)
		return ClkClient;
	if (strcasecmp(s, "layer") == 0 || strcasecmp(s, "layershell") == 0 ||
			strcasecmp(s, "ClkLayerShell") == 0)
		return ClkLayerShell;
	return ClkRoot;
}

static uint32_t
parse_button_state(lua_State *L, int idx)
{
	if (lua_isnumber(L, idx))
		return (uint32_t)lua_tointeger(L, idx);
	if (lua_isstring(L, idx)) {
		const char *s = lua_tostring(L, idx);
		if (strcasecmp(s, "pressed") == 0 ||
				strcasecmp(s, "WLR_BUTTON_PRESSED") == 0)
			return WLR_BUTTON_PRESSED;
		if (strcasecmp(s, "released") == 0 ||
				strcasecmp(s, "WLR_BUTTON_RELEASED") == 0)
			return WLR_BUTTON_RELEASED;
	}
	return WLR_BUTTON_PRESSED;
}

static enum wl_output_transform
parse_transform(lua_State *L, int idx)
{
	const char *s;
	uint32_t v;

	if (lua_isnumber(L, idx))
		return (enum wl_output_transform)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return WL_OUTPUT_TRANSFORM_NORMAL;

	s = lua_tostring(L, idx);
	if (parse_const(s, &v))
		return (enum wl_output_transform)v;
	if (strcasecmp(s, "normal") == 0)
		return WL_OUTPUT_TRANSFORM_NORMAL;
	if (strcmp(s, "90") == 0)
		return WL_OUTPUT_TRANSFORM_90;
	if (strcmp(s, "180") == 0)
		return WL_OUTPUT_TRANSFORM_180;
	if (strcmp(s, "270") == 0)
		return WL_OUTPUT_TRANSFORM_270;
	if (strcasecmp(s, "flipped") == 0)
		return WL_OUTPUT_TRANSFORM_FLIPPED;
	if (strcasecmp(s, "flipped-90") == 0)
		return WL_OUTPUT_TRANSFORM_FLIPPED_90;
	if (strcasecmp(s, "flipped-180") == 0)
		return WL_OUTPUT_TRANSFORM_FLIPPED_180;
	if (strcasecmp(s, "flipped-270") == 0)
		return WL_OUTPUT_TRANSFORM_FLIPPED_270;
	return WL_OUTPUT_TRANSFORM_NORMAL;
}

static enum wlr_log_importance
parse_log_level(lua_State *L, int idx)
{
	if (lua_isnumber(L, idx))
		return (enum wlr_log_importance)lua_tointeger(L, idx);
	if (lua_isstring(L, idx)) {
		const char *s = lua_tostring(L, idx);
		if (strcasecmp(s, "silent") == 0)
			return WLR_SILENT;
		if (strcasecmp(s, "debug") == 0)
			return WLR_DEBUG;
		if (strcasecmp(s, "info") == 0)
			return WLR_INFO;
		if (strcasecmp(s, "warning") == 0 || strcasecmp(s, "warn") == 0)
			return WLR_ERROR;
		if (strcasecmp(s, "error") == 0)
			return WLR_ERROR;
	}
	return WLR_ERROR;
}

static enum libinput_config_scroll_method
parse_scroll_method(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (enum libinput_config_scroll_method)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return LIBINPUT_CONFIG_SCROLL_2FG;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "none") == 0 || strcasecmp(s, "no_scroll") == 0)
		return LIBINPUT_CONFIG_SCROLL_NO_SCROLL;
	if (strcasecmp(s, "edge") == 0)
		return LIBINPUT_CONFIG_SCROLL_EDGE;
	if (strcasecmp(s, "button") == 0 || strcasecmp(s, "on_button_down") == 0)
		return LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN;
	return LIBINPUT_CONFIG_SCROLL_2FG;
}

static enum libinput_config_click_method
parse_click_method(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (enum libinput_config_click_method)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "none") == 0)
		return LIBINPUT_CONFIG_CLICK_METHOD_NONE;
	if (strcasecmp(s, "clickfinger") == 0 || strcasecmp(s, "click_finger") == 0)
		return LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER;
	return LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS;
}

static uint32_t
parse_send_events(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (uint32_t)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "disabled") == 0)
		return LIBINPUT_CONFIG_SEND_EVENTS_DISABLED;
	if (strcasecmp(s, "disabled_on_external_mouse") == 0)
		return LIBINPUT_CONFIG_SEND_EVENTS_DISABLED_ON_EXTERNAL_MOUSE;
	return LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
}

static enum libinput_config_accel_profile
parse_accel_profile(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (enum libinput_config_accel_profile)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "flat") == 0)
		return LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT;
	return LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
}

static enum libinput_config_tap_button_map
parse_button_map(lua_State *L, int idx)
{
	const char *s;
	if (lua_isnumber(L, idx))
		return (enum libinput_config_tap_button_map)lua_tointeger(L, idx);
	if (!lua_isstring(L, idx))
		return LIBINPUT_CONFIG_TAP_MAP_LRM;
	s = lua_tostring(L, idx);
	if (strcasecmp(s, "lmr") == 0)
		return LIBINPUT_CONFIG_TAP_MAP_LMR;
	return LIBINPUT_CONFIG_TAP_MAP_LRM;
}

/* ------------------------------------------------------------------ */
/* argument / binding parsers                                          */
/* ------------------------------------------------------------------ */

static const char **
build_argv(Config *c, lua_State *L, int idx)
{
	size_t n = lua_rawlen(L, idx);
	size_t i;
	const char **argv = own(c, (n + 1) * sizeof(char *));
	for (i = 0; i < n; i++) {
		lua_rawgeti(L, idx, (lua_Integer)i + 1);
		if (lua_isstring(L, -1))
			argv[i] = own_str(c, lua_tostring(L, -1));
		lua_pop(L, 1);
	}
	argv[n] = NULL;
	return argv;
}

static const char **
build_shell_cmd(Config *c, const char *cmd)
{
	const char **argv = own(c, 4 * sizeof(char *));
	argv[0] = "/bin/sh";
	argv[1] = "-c";
	argv[2] = own_str(c, cmd);
	argv[3] = NULL;
	return argv;
}

static void
parse_arg(Config *c, lua_State *L, int idx, Arg *out)
{
	int have = 0;
	memset(out, 0, sizeof(*out));

	if (lua_isnil(L, idx))
		return;
	if (lua_isnumber(L, idx)) {
		out->i = (int)lua_tointeger(L, idx);
		return;
	}
	if (lua_isstring(L, idx)) {
		uint32_t v;
		const char *s = lua_tostring(L, idx);
		if (parse_const(s, &v)) {
			out->ui = v;
		} else {
			const char **argv = own(c, 2 * sizeof(char *));
			argv[0] = own_str(c, s);
			argv[1] = NULL;
			out->v = argv;
		}
		return;
	}
	if (!lua_istable(L, idx))
		return;

	lua_getfield(L, idx, "ui");
	if (!lua_isnil(L, -1)) {
		if (lua_isnumber(L, -1))
			out->ui = (uint32_t)lua_tointeger(L, -1);
		else if (lua_isstring(L, -1)) {
			uint32_t v;
			if (parse_const(lua_tostring(L, -1), &v))
				out->ui = v;
		}
		have = 1;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "i");
	if (lua_isnumber(L, -1)) {
		out->i = (int)lua_tointeger(L, -1);
		have = 1;
	} else if (lua_isstring(L, -1)) {
		/* named constants such as "WLR_DIRECTION_LEFT" (focusmon, tagmon) */
		uint32_t v;
		if (parse_const(lua_tostring(L, -1), &v)) {
			out->i = (int)v;
			have = 1;
		} else {
			wlr_log(WLR_ERROR, "config: unknown constant \"%s\" in arg.i",
					lua_tostring(L, -1));
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "f");
	if (lua_isnumber(L, -1)) {
		out->f = (float)lua_tonumber(L, -1);
		have = 1;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "v");
	if (!lua_isnil(L, -1)) {
		if (lua_istable(L, -1))
			out->v = build_argv(c, L, lua_gettop(L));
		else if (lua_isstring(L, -1)) {
			const char **argv = own(c, 2 * sizeof(char *));
			argv[0] = own_str(c, lua_tostring(L, -1));
			argv[1] = NULL;
			out->v = argv;
		}
		have = 1;
	}
	lua_pop(L, 1);

	lua_getfield(L, idx, "sh");
	if (lua_isstring(L, -1)) {
		out->v = build_shell_cmd(c, lua_tostring(L, -1));
		have = 1;
	}
	lua_pop(L, 1);

	if (!have) {
		size_t n = lua_rawlen(L, idx);
		if (n > 0) {
			lua_rawgeti(L, idx, 1);
			if (lua_isstring(L, -1))
				out->v = build_argv(c, L, idx);
			else if (lua_isnumber(L, -1))
				out->i = (int)lua_tointeger(L, -1);
			lua_pop(L, 1);
		}
	}
}

static void
parse_arg_field(Config *c, lua_State *L, int idx, const char *name, Arg *out)
{
	lua_getfield(L, idx, name);
	parse_arg(c, L, lua_gettop(L), out);
	lua_pop(L, 1);
}

static void
load_keys(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	Key *keys;

	lua_getglobal(L, "keys");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	keys = own(c, (n ? n : 1) * sizeof(*keys));
	for (i = 0; i < n; i++) {
		const char *action;
		void (*func)(const Arg *);
		xkb_keysym_t sym;

		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}

		action = field_str(L, lua_gettop(L), "action");
		func = lookup_action(action);
		sym = field_keysym(L, lua_gettop(L), "key");
		if (sym == XKB_KEY_NoSymbol)
			sym = field_keysym(L, lua_gettop(L), "keysym");
		if (!func || sym == XKB_KEY_NoSymbol) {
			wlr_log(WLR_ERROR, "config: ignoring key binding (action=%s)",
					action ? action : "nil");
			lua_pop(L, 1);
			continue;
		}

		keys[out].mod = field_mods(L, lua_gettop(L), "mod");
		if (!keys[out].mod)
			keys[out].mod = field_mods(L, lua_gettop(L), "mods");
		keys[out].keysym = sym;
		keys[out].func = func;
		parse_arg_field(c, L, lua_gettop(L), "arg", &keys[out].arg);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->keys = keys;
	c->nkeys = out;
}

static void
load_buttons(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	Button *buttons;

	lua_getglobal(L, "buttons");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	buttons = own(c, (n ? n : 1) * sizeof(*buttons));
	for (i = 0; i < n; i++) {
		const char *action;
		void (*func)(const Arg *);
		uint32_t button;

		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}

		action = field_str(L, lua_gettop(L), "action");
		func = lookup_action(action);
		button = field_button(L, lua_gettop(L), "button");
		if (!func || !button) {
			wlr_log(WLR_ERROR, "config: ignoring mouse binding (action=%s)",
					action ? action : "nil");
			lua_pop(L, 1);
			continue;
		}

		lua_getfield(L, lua_gettop(L), "click");
		buttons[out].click = lua_isnil(L, -1) ? ClkClient :
			parse_click(L, lua_gettop(L));
		lua_pop(L, 1);
		buttons[out].mod = field_mods(L, lua_gettop(L), "mod");
		buttons[out].button = button;
		buttons[out].func = func;
		parse_arg_field(c, L, lua_gettop(L), "arg", &buttons[out].arg);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->buttons = buttons;
	c->nbuttons = out;
}

static void
load_tablet_buttons(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	TabletButton *buttons;

	lua_getglobal(L, "tabletbuttons");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	buttons = own(c, (n ? n : 1) * sizeof(*buttons));
	for (i = 0; i < n; i++) {
		const char *action;
		void (*func)(const Arg *);
		uint32_t button;

		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}

		action = field_str(L, lua_gettop(L), "action");
		func = lookup_action(action);
		button = field_button(L, lua_gettop(L), "button");
		if (!func || !button) {
			lua_pop(L, 1);
			continue;
		}

		buttons[out].button = button;
		lua_getfield(L, lua_gettop(L), "state");
		buttons[out].state = parse_button_state(L, lua_gettop(L));
		lua_pop(L, 1);
		buttons[out].func = func;
		parse_arg_field(c, L, lua_gettop(L), "arg", &buttons[out].arg);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->tabletbuttons = buttons;
	c->ntabletbuttons = out;
}

static void
load_tablet_pad_buttons(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	TabletPadButton *buttons;

	lua_getglobal(L, "tabletpadbuttons");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	buttons = own(c, (n ? n : 1) * sizeof(*buttons));
	for (i = 0; i < n; i++) {
		const char *action;
		void (*func)(const Arg *);
		uint32_t button;

		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}

		action = field_str(L, lua_gettop(L), "action");
		func = lookup_action(action);
		button = field_button(L, lua_gettop(L), "button");
		if (!func || !button) {
			lua_pop(L, 1);
			continue;
		}

		buttons[out].button = button;
		lua_getfield(L, lua_gettop(L), "state");
		buttons[out].state = parse_button_state(L, lua_gettop(L));
		lua_pop(L, 1);
		buttons[out].func = func;
		parse_arg_field(c, L, lua_gettop(L), "arg", &buttons[out].arg);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->tabletpadbuttons = buttons;
	c->ntabletpadbuttons = out;
}

static void
load_rules(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	Rule *rules;

	lua_getglobal(L, "rules");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	rules = own(c, (n ? n : 1) * sizeof(*rules));
	for (i = 0; i < n; i++) {
		int top;
		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		top = lua_gettop(L);
		rules[out].id = field_ownstr(c, L, top, "app_id");
		if (!rules[out].id)
			rules[out].id = field_ownstr(c, L, top, "id");
		rules[out].title = field_ownstr(c, L, top, "title");
		rules[out].tags = (uint32_t)field_int(L, top, "tags", 0);
		rules[out].monitor = field_int(L, top, "monitor", -1);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->rules = rules;
	c->nrules = out;
}

static void
load_monrules(Config *c, lua_State *L)
{
	size_t n, i, out = 0;
	MonitorRule *rules;

	lua_getglobal(L, "monrules");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = lua_rawlen(L, -1);
	rules = own(c, (n ? n : 1) * sizeof(*rules));
	for (i = 0; i < n; i++) {
		int top;
		lua_rawgeti(L, -1, (lua_Integer)i + 1);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		top = lua_gettop(L);
		rules[out].name = field_ownstr(c, L, top, "name");
		rules[out].scale = (float)field_num(L, top, "scale", 1.0);
		lua_getfield(L, top, "transform");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_getfield(L, top, "rr");
		}
		rules[out].rr = parse_transform(L, lua_gettop(L));
		lua_pop(L, 1);
		rules[out].x = field_int(L, top, "x", -1);
		rules[out].y = field_int(L, top, "y", -1);
		rules[out].resx = field_int(L, top, "resx",
				field_int(L, top, "width", 0));
		rules[out].resy = field_int(L, top, "resy",
				field_int(L, top, "height", 0));
		rules[out].rate = (float)field_num(L, top, "rate", 0.0);
		rules[out].mode = field_int(L, top, "mode", -1);
		rules[out].adaptive = field_int(L, top, "adaptive", 0);
		out++;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);

	c->monrules = rules;
	c->nmonrules = out;
}

static void
load_xkb_rules(Config *c, lua_State *L)
{
	int top;
	lua_getglobal(L, "xkb_rules");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	top = lua_gettop(L);
	c->xkb_rules.rules = field_ownstr(c, L, top, "rules");
	c->xkb_rules.model = field_ownstr(c, L, top, "model");
	c->xkb_rules.layout = field_ownstr(c, L, top, "layout");
	c->xkb_rules.variant = field_ownstr(c, L, top, "variant");
	c->xkb_rules.options = field_ownstr(c, L, top, "options");
	lua_pop(L, 1);
}

/* ------------------------------------------------------------------ */
/* defaults / loading                                                  */
/* ------------------------------------------------------------------ */

/*
 * Built-in bindings and monitor rule.  They are used when no config file is
 * found, when it fails to load, or when it does not define the corresponding
 * table, so a broken config.lua never leaves the session without a way to
 * start a terminal, reload the config or quit.
 */
static void
add_fallback_bindings(Config *c)
{
	static const char *const term[] = { "foot", NULL };
	void (*spawn_fn)(const Arg *) = lookup_action("spawn");
	void (*quit_fn)(const Arg *) = lookup_action("quit");
	void (*reload_fn)(const Arg *) = lookup_action("reloadconfig");
	void (*chvt_fn)(const Arg *) = lookup_action("chvt");
	void (*moveresize_fn)(const Arg *) = lookup_action("moveresize");
	const char **argv;
	Key *k;
	Button *b;
	size_t nk = 0, nb = 0;
	int n;

	k = own(c, (3 + 1 + 12) * sizeof(*k));
	if (spawn_fn) {
		argv = own(c, sizeof(term));
		argv[0] = term[0];
		argv[1] = NULL;
		k[nk].mod = WLR_MODIFIER_LOGO;
		k[nk].keysym = XKB_KEY_q;
		k[nk].func = spawn_fn;
		k[nk].arg.v = argv;
		nk++;
	}
	if (quit_fn) {
		k[nk].mod = WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT;
		k[nk].keysym = XKB_KEY_e;
		k[nk].func = quit_fn;
		nk++;
		k[nk].mod = WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT;
		k[nk].keysym = XKB_KEY_Terminate_Server;
		k[nk].func = quit_fn;
		nk++;
	}
	if (reload_fn) {
		k[nk].mod = WLR_MODIFIER_LOGO | WLR_MODIFIER_SHIFT;
		k[nk].keysym = XKB_KEY_r;
		k[nk].func = reload_fn;
		nk++;
	}
	if (chvt_fn) {
		for (n = 1; n <= 12; n++) {
			k[nk].mod = WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT;
			k[nk].keysym = XKB_KEY_XF86Switch_VT_1 + (xkb_keysym_t)(n - 1);
			k[nk].func = chvt_fn;
			k[nk].arg.ui = (uint32_t)n;
			nk++;
		}
	}
	c->keys = k;
	c->nkeys = nk;

	b = own(c, 2 * sizeof(*b));
	if (moveresize_fn) {
		b[nb].click = ClkClient;
		b[nb].mod = WLR_MODIFIER_LOGO;
		b[nb].button = BTN_LEFT;
		b[nb].func = moveresize_fn;
		b[nb].arg.ui = CurMove;
		nb++;
		b[nb].click = ClkClient;
		b[nb].mod = WLR_MODIFIER_LOGO;
		b[nb].button = BTN_RIGHT;
		b[nb].func = moveresize_fn;
		b[nb].arg.ui = CurResize;
		nb++;
	}
	c->buttons = b;
	c->nbuttons = nb;
}

static void
add_fallback_monrule(Config *c)
{
	/* matches every output, autoconfigured position, preferred mode */
	MonitorRule *r = own(c, sizeof(*r));
	r->name = NULL;
	r->scale = 1.0f;
	r->rr = WL_OUTPUT_TRANSFORM_NORMAL;
	r->x = -1;
	r->y = -1;
	r->mode = 0;
	c->monrules = r;
	c->nmonrules = 1;
}

/* ------------------------------------------------------------------ */
/* pop-up menu                                                         */
/* ------------------------------------------------------------------ */

#define MENU_MAX_DEPTH 8

static void
menu_defaults(MenuSettings *m)
{
	m->font = "monospace:pixelsize=16";
	m->terminal = "foot";
	m->title = "menu";
	m->width = 220;
	m->row_height = 30;
	m->hover_delay = 200;
	m->apps_max = 6;
	set_color(m->background, 0x1e1e2eff);
	set_color(m->text, 0xcdd6f4ff);
	set_color(m->selected_background, 0x89b4faff);
	set_color(m->selected_text, 0x11111bff);
	set_color(m->separator, 0x45475aff);
}

static MenuCfg *
load_menu_items(Config *c, lua_State *L, int idx, int level)
{
	MenuCfg *menu = own(c, sizeof(*menu));
	size_t n = lua_rawlen(L, idx), i, out = 0;

	menu->items = own(c, (n ? n : 1) * sizeof(*menu->items));
	for (i = 0; i < n; i++) {
		MenuItemCfg *it = &menu->items[out];
		int t;

		memset(it, 0, sizeof(*it)); /* a skipped item must not leak into the next */
		lua_rawgeti(L, idx, (lua_Integer)i + 1);
		t = lua_gettop(L);
		if (!lua_istable(L, t)) {
			wlr_log(WLR_ERROR, "config: menu: item %zu is not a table", i + 1);
			lua_pop(L, 1);
			continue;
		}

		it->separator = field_int(L, t, "separator", 0);
		if (!it->separator) {
			it->name = field_ownstr(c, L, t, "name");
			if (!it->name) {
				wlr_log(WLR_ERROR, "config: menu: item %zu has no name", i + 1);
				lua_pop(L, 1);
				continue;
			}
			it->cmd = field_ownstr(c, L, t, "cmd");
			it->terminal = field_int(L, t, "terminal", 0);
			it->urgent = field_int(L, t, "urgent", 0);

			it->kill = field_int(L, t, "kill", 0);
			it->apps = field_int(L, t, "apps", 0);
			it->apps_max = field_int(L, t, "apps_max", 0);
			if (!it->kill && !it->apps) {
				lua_getfield(L, t, "items");
				if (lua_istable(L, -1)) {
					if (level + 1 >= MENU_MAX_DEPTH) {
						wlr_log(WLR_ERROR, "config: menu: \"%s\" is nested too "
								"deep (max %d levels)", it->name, MENU_MAX_DEPTH);
						lua_pop(L, 2);
						continue;
					}
					it->sub = load_menu_items(c, L, lua_gettop(L), level + 1);
				}
				lua_pop(L, 1);
			}
			if (!it->sub && !it->cmd && !it->kill && !it->apps) {
				wlr_log(WLR_ERROR, "config: menu: \"%s\" has neither cmd, items, "
						"kill nor apps", it->name);
				lua_pop(L, 1);
				continue;
			}
		}
		out++;
		lua_pop(L, 1);
	}
	menu->nitems = out;
	return menu;
}

/* Must run after the titlebar_* globals have been read: the menu titlebar
 * inherits them unless the menu table sets its own. */
static void
load_menu(Config *c, lua_State *L)
{
	MenuSettings *m = &c->menu;
	static const char *const tb_state[] = { "focused", "unfocused", "urgent" };
	static const char *const col_names[] = { "background", "text",
		"selected_background", "selected_text", "separator" };
	float *cols[] = { m->background, m->text, m->selected_background,
		m->selected_text, m->separator };
	const float *tbbg[] = { c->focused_titlebar_color, c->unfocused_titlebar_color,
		c->urgent_titlebar_color };
	const float *tbfg[] = { c->focused_titlebar_text_color,
		c->unfocused_titlebar_text_color, c->urgent_titlebar_text_color };
	char key[64];
	const char *s;
	int t, i, items;

	lua_getglobal(L, "menu");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	t = lua_gettop(L);

	/* the titlebar follows the window titlebars unless overridden */
	m->titlebar_height = (int)c->titlebar_height;
	m->titlebar_padding = (int)c->titlebar_padding;
	m->titlebar_font = c->titlebar_font;
	for (i = 0; i < 3; i++) {
		memcpy(m->titlebar_color[i], tbbg[i], sizeof(m->titlebar_color[i]));
		memcpy(m->titlebar_text_color[i], tbfg[i], sizeof(m->titlebar_text_color[i]));
	}

	if ((s = field_str(L, t, "font")))
		m->font = own_str(c, s);
	if ((s = field_str(L, t, "titlebar_font")))
		m->titlebar_font = own_str(c, s);
	if ((s = field_str(L, t, "terminal")))
		m->terminal = own_str(c, s);
	if ((s = field_str(L, t, "title")))
		m->title = own_str(c, s);
	m->width = field_int(L, t, "width", m->width);
	m->row_height = field_int(L, t, "row_height", m->row_height);
	m->hover_delay = field_int(L, t, "hover_delay", m->hover_delay);
	m->apps_max = field_int(L, t, "apps_max", m->apps_max);
	m->titlebar_height = field_int(L, t, "titlebar_height", m->titlebar_height);
	m->titlebar_padding = field_int(L, t, "titlebar_padding", m->titlebar_padding);

	for (i = 0; i < 3; i++) {
		snprintf(key, sizeof(key), "%s_titlebar_color", tb_state[i]);
		field_color(L, t, key, m->titlebar_color[i]);
		snprintf(key, sizeof(key), "%s_titlebar_text_color", tb_state[i]);
		field_color(L, t, key, m->titlebar_text_color[i]);
	}

	lua_getfield(L, t, "colors");
	if (lua_istable(L, -1))
		for (i = 0; i < (int)(sizeof(col_names) / sizeof(col_names[0])); i++)
			field_color(L, lua_gettop(L), col_names[i], cols[i]);
	lua_pop(L, 1);

	/* the menu is opaque: alpha in the colours is ignored */
	for (i = 0; i < (int)(sizeof(col_names) / sizeof(col_names[0])); i++)
		cols[i][3] = 1.0f;
	for (i = 0; i < 3; i++) {
		m->titlebar_color[i][3] = 1.0f;
		m->titlebar_text_color[i][3] = 1.0f;
	}

	if (m->row_height < 12)
		m->row_height = 12;
	if (m->width < 1)
		m->width = 1;
	if (m->hover_delay < 0)
		m->hover_delay = 0;
	if (m->apps_max < 1)
		m->apps_max = 1;
	else if (m->apps_max > 100)
		m->apps_max = 100;
	if (m->titlebar_padding < 0)
		m->titlebar_padding = 0;
	if (m->titlebar_height < 0)
		m->titlebar_height = 0;
	else if (m->titlebar_height > 0 && m->titlebar_height < 8)
		m->titlebar_height = 8;

	lua_getfield(L, t, "items");
	items = lua_gettop(L);
	if (lua_istable(L, items)) {
		MenuCfg *root = load_menu_items(c, L, items, 0);
		if (root->nitems)
			m->root = root;
		else
			wlr_log(WLR_ERROR, "config: menu: the items list is empty");
	} else {
		wlr_log(WLR_ERROR, "config: menu: there is no items list");
	}
	lua_pop(L, 2); /* items, menu */
}

static void
config_defaults(Config *c)
{
	memset(c, 0, sizeof(*c));

	c->tabletmaptosurface = 1;
	c->sloppyfocus = 1;
	c->bypass_surface_visibility = 0;

	c->zoommin = 0.3;
	c->zoommax = 1.0;
	c->animatezoom = 1;
	c->zoomduration = 0.33;
	c->zoombezier = "0.22,1.0,0.36,1.0";
	c->movecanvasmouse_multiplier_is_affected_by_zoom = 1;
	c->zoom_in_towards_cursor = 1;
	c->zoom_out_towards_cursor = 0;

	c->animatepan = 1;
	c->panduration = 0.30;
	c->panbezier = "0.22,1.0,0.36,1.0";
	c->cursortheme = NULL;
	c->cursorsize = 0;
	c->animateclose = 1;
	c->closeduration = 0.12;
	c->closescale = 0.85;
	c->closefade = 1.3;
	c->closebezier = "0.32,0.0,0.67,0.0";
	c->inertia = 1;
	c->inertiacanvas = 1;
	c->inertiafriction = 4.5;
	c->inertialaunch = 250.0;
	c->inertiastop = 25.0;
	c->inertiamaxspeed = 6000.0;
	c->dragsmooth = 0.06;
	c->canvassmooth = 0.06;
	c->resizesmooth = 0.05;
	c->snaprelease = 30.0;

	c->spawnregion_style = 2;
	set_color(c->spawnregion_color, 0xFDD9C667);
	c->spawnregion_innerborderpx = 3;
	c->spawnregion_outerborderpx = 7;
	set_color(c->spawnregion_inner_border_color, 0xC9B8B6ff);
	set_color(c->spawnregion_outer_border_color, 0x430a03ff);

	set_color(c->rootcolor, 0x22222267);
	c->fullscreen_bg[0] = 0.0f;
	c->fullscreen_bg[1] = 0.0f;
	c->fullscreen_bg[2] = 0.0f;
	c->fullscreen_bg[3] = 1.0f;

	c->innerborderpx = 4;
	set_color(c->focused_inner_border_color, 0xFDD9C6ff);
	set_color(c->urgent_inner_border_color, 0xFDD9C6ff);
	set_color(c->unfocused_inner_border_color, 0x7B565600);

	c->middleborderpx = 0;
	set_color(c->focused_middle_border_color, 0x0a0100ff);
	set_color(c->urgent_middle_border_color, 0x0a0100ff);
	set_color(c->unfocused_middle_border_color, 0x1e1c1c00);

	c->outerborderpx = 6;
	set_color(c->focused_outer_border_color, 0x0a0100ff);
	set_color(c->urgent_outer_border_color, 0x0a0100ff);
	set_color(c->unfocused_outer_border_color, 0x1e1c1c00);

	c->titlebar_style = TitlebarFull;
	c->titlebar_height = 24;
	c->titlebar_padding = 8;
	c->titlebar_font = "monospace:size=10";
	set_color(c->focused_titlebar_color, 0xFDD9C6ff);
	set_color(c->unfocused_titlebar_color, 0x3a2e2eff);
	set_color(c->urgent_titlebar_color, 0xFDD9C6ff);
	set_color(c->focused_titlebar_text_color, 0x0a0100ff);
	set_color(c->unfocused_titlebar_text_color, 0xb8a8a6ff);
	set_color(c->urgent_titlebar_text_color, 0x0a0100ff);

	menu_defaults(&c->menu);

	c->tablet_area[0] = 0.4;
	c->tablet_area[1] = 0.4;
	c->tablet_area[2] = 0.4;
	c->tablet_area[3] = 0.4;

	c->tagcount = 9;
	c->log_level = WLR_ERROR;
	c->center_new_windows = 0;
	c->snap_gap = 0;

	c->xkb_rules.layout = "us, ru";
	c->xkb_rules.options = "grp:alt_shift_toggle";
	c->repeat_rate = 40;
	c->repeat_delay = 250;

	c->tap_to_click = 1;
	c->tap_and_drag = 1;
	c->drag_lock = 1;
	c->natural_scrolling = 0;
	c->disable_while_typing = 1;
	c->left_handed = 0;
	c->middle_button_emulation = 0;
	c->scroll_method = LIBINPUT_CONFIG_SCROLL_2FG;
	c->click_method = LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS;
	c->send_events_mode = LIBINPUT_CONFIG_SEND_EVENTS_ENABLED;
	c->accel_profile = LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE;
	c->accel_speed = 0.0;
	c->button_map = LIBINPUT_CONFIG_TAP_MAP_LRM;

	c->modkey = WLR_MODIFIER_LOGO;
	c->alt_modkey = WLR_MODIFIER_ALT;

	add_fallback_bindings(c);
	add_fallback_monrule(c);
}

static void
load_autostart(Config *c, lua_State *L)
{
	char **cmds;
	size_t n, count, i;

	lua_getglobal(L, "autostart");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}

	n = (size_t)lua_rawlen(L, -1);
	if (n == 0) {
		lua_pop(L, 1);
		return;
	}

	cmds = own(c, n * sizeof(*cmds));
	count = 0;
	for (i = 1; i <= n; i++) {
		lua_rawgeti(L, -1, (lua_Integer)i);
		if (lua_type(L, -1) == LUA_TSTRING) {
			const char *s = lua_tostring(L, -1);
			if (s && *s)
				cmds[count++] = own_str(c, s);
		}
		lua_pop(L, 1);
	}
	c->autostart = cmds;
	c->n_autostart = count;
	lua_pop(L, 1);
}

static void
load_all(Config *c, lua_State *L)
{
	int top;

	load_autostart(c, L);

	c->tabletmaptosurface = global_bool(L, "tabletmaptosurface",
			c->tabletmaptosurface);
	c->sloppyfocus = global_bool(L, "sloppyfocus", c->sloppyfocus);
	c->bypass_surface_visibility = global_bool(L, "bypass_surface_visibility",
			c->bypass_surface_visibility);

	c->zoommin = global_num(L, "ZOOMMIN", c->zoommin);
	c->zoommax = global_num(L, "ZOOMMAX", c->zoommax);
	c->animatezoom = global_bool(L, "animatezoom", c->animatezoom);
	c->zoomduration = global_num(L, "zoomduration", c->zoomduration);
	{
		char *bezier = global_str(c, L, "zoombezier", NULL);
		if (bezier)
			c->zoombezier = bezier;
	}
	c->movecanvasmouse_multiplier_is_affected_by_zoom = global_bool(L,
			"movecanvasmouse_multiplier_is_affected_by_zoom",
			c->movecanvasmouse_multiplier_is_affected_by_zoom);
	c->zoom_in_towards_cursor = global_bool(L, "ZOOM_IN_TOWARDS_CURSOR",
			c->zoom_in_towards_cursor);
	c->zoom_out_towards_cursor = global_bool(L, "ZOOM_OUT_TOWARDS_CURSOR",
			c->zoom_out_towards_cursor);

	c->animatepan = global_bool(L, "animatepan", c->animatepan);
	c->panduration = global_num(L, "panduration", c->panduration);
	{
		char *bezier = global_str(c, L, "panbezier", NULL);
		if (bezier)
			c->panbezier = bezier;
	}
	c->cursortheme = global_str(c, L, "cursortheme", NULL);
	c->cursorsize = (int)global_num(L, "cursorsize", c->cursorsize);
	c->animateclose = global_bool(L, "animateclose", c->animateclose);
	c->closeduration = global_num(L, "closeduration", c->closeduration);
	c->closescale = global_num(L, "closescale", c->closescale);
	c->closefade = global_num(L, "closefade", c->closefade);
	{
		char *bezier = global_str(c, L, "closebezier", NULL);
		if (bezier)
			c->closebezier = bezier;
	}
	c->inertia = global_bool(L, "inertia", c->inertia);
	c->inertiacanvas = global_bool(L, "inertiacanvas", c->inertiacanvas);
	c->inertiafriction = global_num(L, "inertiafriction", c->inertiafriction);
	c->inertialaunch = global_num(L, "inertialaunch", c->inertialaunch);
	c->inertiastop = global_num(L, "inertiastop", c->inertiastop);
	c->inertiamaxspeed = global_num(L, "inertiamaxspeed", c->inertiamaxspeed);
	c->dragsmooth = global_num(L, "dragsmooth", c->dragsmooth);
	c->canvassmooth = global_num(L, "canvassmooth", c->canvassmooth);
	c->resizesmooth = global_num(L, "resizesmooth", c->resizesmooth);
	c->snaprelease = global_num(L, "snaprelease", c->snaprelease);

	c->spawnregion_style = global_int(L, "SPAWNREGION_STYLE",
			c->spawnregion_style);
	global_color(L, "SPAWNREGION_COLOR", c->spawnregion_color);
	c->spawnregion_innerborderpx = (unsigned int)global_int(L,
			"spawnregion_innerborderpx", (int)c->spawnregion_innerborderpx);
	c->spawnregion_outerborderpx = (unsigned int)global_int(L,
			"spawnregion_outerborderpx", (int)c->spawnregion_outerborderpx);
	global_color(L, "spawnregion_inner_border_color",
			c->spawnregion_inner_border_color);
	global_color(L, "spawnregion_outer_border_color",
			c->spawnregion_outer_border_color);

	global_color(L, "rootcolor", c->rootcolor);
	global_color(L, "fullscreen_bg", c->fullscreen_bg);

	c->innerborderpx = (unsigned int)global_int(L, "innerborderpx",
			(int)c->innerborderpx);
	global_color(L, "focused_inner_border_color",
			c->focused_inner_border_color);
	global_color(L, "urgent_inner_border_color",
			c->urgent_inner_border_color);
	global_color(L, "unfocused_inner_border_color",
			c->unfocused_inner_border_color);

	c->middleborderpx = (unsigned int)global_int(L, "middleborderpx",
			(int)c->middleborderpx);
	global_color(L, "focused_middle_border_color",
			c->focused_middle_border_color);
	global_color(L, "urgent_middle_border_color",
			c->urgent_middle_border_color);
	global_color(L, "unfocused_middle_border_color",
			c->unfocused_middle_border_color);

	c->outerborderpx = (unsigned int)global_int(L, "outerborderpx",
			(int)c->outerborderpx);
	global_color(L, "focused_outer_border_color",
			c->focused_outer_border_color);
	global_color(L, "urgent_outer_border_color",
			c->urgent_outer_border_color);
	global_color(L, "unfocused_outer_border_color",
			c->unfocused_outer_border_color);

	{
		int v = global_int(L, "titlebar_height", (int)c->titlebar_height);
		char *font;
		const char *style;

		lua_getglobal(L, "titlebar_style");
		style = lua_tostring(L, -1);
		if (style && !strcmp(style, "tab"))
			c->titlebar_style = TitlebarTab;
		else if (style && strcmp(style, "full"))
			wlr_log(WLR_ERROR, "config: unknown titlebar_style %s (using full)", style);
		lua_pop(L, 1);

		c->titlebar_height = v > 0 ? (unsigned int)v : 0;
		v = global_int(L, "titlebar_padding", (int)c->titlebar_padding);
		c->titlebar_padding = v > 0 ? (unsigned int)v : 0;
		font = global_str(c, L, "titlebar_font", NULL);
		if (font)
			c->titlebar_font = font;
	}
	global_color(L, "focused_titlebar_color", c->focused_titlebar_color);
	global_color(L, "unfocused_titlebar_color", c->unfocused_titlebar_color);
	global_color(L, "urgent_titlebar_color", c->urgent_titlebar_color);
	global_color(L, "focused_titlebar_text_color",
			c->focused_titlebar_text_color);
	global_color(L, "unfocused_titlebar_text_color",
			c->unfocused_titlebar_text_color);
	global_color(L, "urgent_titlebar_text_color",
			c->urgent_titlebar_text_color);

	global_array4(L, "tablet_area", c->tablet_area);

	c->tagcount = (unsigned int)global_int(L, "TAGCOUNT", (int)c->tagcount);
	if (c->tagcount < 1)
		c->tagcount = 1;
	if (c->tagcount > MAX_TAGCOUNT)
		c->tagcount = MAX_TAGCOUNT;

	lua_getglobal(L, "log_level");
	c->log_level = parse_log_level(L, lua_gettop(L));
	lua_pop(L, 1);

	c->center_new_windows = global_bool(L, "CENTER_NEW_WINDOWS",
			c->center_new_windows);
	c->snap_gap = global_int(L, "SNAP_GAP", c->snap_gap);
	if (c->snap_gap < 0)
		c->snap_gap = 0;

	load_rules(c, L);
	load_monrules(c, L);
	load_xkb_rules(c, L);

	c->repeat_rate = global_int(L, "repeat_rate", c->repeat_rate);
	c->repeat_delay = global_int(L, "repeat_delay", c->repeat_delay);

	c->tap_to_click = global_bool(L, "tap_to_click", c->tap_to_click);
	c->tap_and_drag = global_bool(L, "tap_and_drag", c->tap_and_drag);
	c->drag_lock = global_bool(L, "drag_lock", c->drag_lock);
	c->natural_scrolling = global_bool(L, "natural_scrolling",
			c->natural_scrolling);
	c->disable_while_typing = global_bool(L, "disable_while_typing",
			c->disable_while_typing);
	c->left_handed = global_bool(L, "left_handed", c->left_handed);
	c->middle_button_emulation = global_bool(L, "middle_button_emulation",
			c->middle_button_emulation);

	lua_getglobal(L, "scroll_method");
	c->scroll_method = parse_scroll_method(L, lua_gettop(L));
	lua_pop(L, 1);
	lua_getglobal(L, "click_method");
	c->click_method = parse_click_method(L, lua_gettop(L));
	lua_pop(L, 1);
	lua_getglobal(L, "send_events_mode");
	c->send_events_mode = parse_send_events(L, lua_gettop(L));
	lua_pop(L, 1);
	lua_getglobal(L, "accel_profile");
	c->accel_profile = parse_accel_profile(L, lua_gettop(L));
	lua_pop(L, 1);
	c->accel_speed = global_num(L, "accel_speed", c->accel_speed);
	lua_getglobal(L, "button_map");
	c->button_map = parse_button_map(L, lua_gettop(L));
	lua_pop(L, 1);

	top = lua_gettop(L);
	lua_getglobal(L, "MODKEY");
	if (!lua_isnil(L, -1))
		c->modkey = parse_mods(L, top + 1);
	lua_pop(L, 1);
	top = lua_gettop(L);
	lua_getglobal(L, "ALT_MODKEY");
	if (!lua_isnil(L, -1))
		c->alt_modkey = parse_mods(L, top + 1);
	lua_pop(L, 1);

	load_keys(c, L);
	load_buttons(c, L);
	load_tablet_buttons(c, L);
	load_tablet_pad_buttons(c, L);
	load_menu(c, L);
}

typedef struct {
	char **v;
	size_t n, cap;
} StrVec;

typedef struct {
	char **stack; /* file currently being executed, innermost last */
	size_t depth, cap;
	StrVec files;
	StrVec dirs;
} LoadCtx;

static LoadCtx *g_load_ctx;
static StrVec g_included_files;
static StrVec g_included_dirs;

static void
strvec_push(StrVec *v, const char *s)
{
	char *copy = strdup(s);

	if (!copy) {
		fprintf(stderr, "eve: out of memory while loading config\n");
		exit(EXIT_FAILURE);
	}
	if (v->n == v->cap) {
		size_t cap = v->cap ? v->cap * 2 : 8;
		char **grown = realloc(v->v, cap * sizeof(*grown));
		if (!grown) {
			free(copy);
			fprintf(stderr, "eve: out of memory while loading config\n");
			exit(EXIT_FAILURE);
		}
		v->v = grown;
		v->cap = cap;
	}
	v->v[v->n++] = copy;
}

static int
strvec_has(const StrVec *v, const char *s)
{
	size_t i;

	for (i = 0; i < v->n; i++)
		if (strcmp(v->v[i], s) == 0)
			return 1;
	return 0;
}

static void
strvec_free(StrVec *v)
{
	size_t i;

	for (i = 0; i < v->n; i++)
		free(v->v[i]);
	free(v->v);
	memset(v, 0, sizeof(*v));
}

static void
load_stack_push(LoadCtx *ctx, const char *path)
{
	char *copy = strdup(path);

	if (!copy) {
		fprintf(stderr, "eve: out of memory while loading config\n");
		exit(EXIT_FAILURE);
	}
	if (ctx->depth == ctx->cap) {
		size_t cap = ctx->cap ? ctx->cap * 2 : 8;
		char **grown = realloc(ctx->stack, cap * sizeof(*grown));
		if (!grown) {
			free(copy);
			fprintf(stderr, "eve: out of memory while loading config\n");
			exit(EXIT_FAILURE);
		}
		ctx->stack = grown;
		ctx->cap = cap;
	}
	ctx->stack[ctx->depth++] = copy;
}

static void
load_stack_pop(LoadCtx *ctx)
{
	if (ctx->depth > 0)
		free(ctx->stack[--ctx->depth]);
}

static char *
path_dirname(const char *path)
{
	const char *slash = strrchr(path, '/');
	size_t len;
	char *dir;

	if (!slash)
		return strdup(".");
	if (slash == path)
		return strdup("/");
	len = (size_t)(slash - path);
	dir = malloc(len + 1);
	if (!dir)
		return NULL;
	memcpy(dir, path, len);
	dir[len] = '\0';
	return dir;
}

static char *
join_path(const char *dir, const char *name)
{
	size_t dlen = strlen(dir), nlen = strlen(name);
	char *out = malloc(dlen + nlen + 2);

	if (!out)
		return NULL;
	snprintf(out, dlen + nlen + 2, "%s/%s", dir, name);
	return out;
}

/* Resolve an include path: ~ is the home directory, absolute paths are kept,
 * relative paths are relative to the file that called include(). */
static char *
resolve_include_path(const char *arg)
{
	LoadCtx *ctx = g_load_ctx;
	const char *base;
	char *expanded = NULL, *dir, *out;
	const char *p = arg;

	if (arg[0] == '~' && arg[1] == '/') {
		const char *home = getenv("HOME");

		if (home && *home) {
			size_t hlen = strlen(home), rlen = strlen(arg + 1);
			expanded = malloc(hlen + rlen + 1);
			if (!expanded)
				return NULL;
			snprintf(expanded, hlen + rlen + 1, "%s%s", home, arg + 1);
			p = expanded;
		}
	}
	if (p[0] == '/') {
		out = strdup(p);
	} else {
		base = (ctx && ctx->depth > 0) ? ctx->stack[ctx->depth - 1]
			: (g_config_path ? g_config_path : ".");
		dir = path_dirname(base);
		out = dir ? join_path(dir, p) : NULL;
		free(dir);
	}
	free(expanded);
	return out;
}

static int
load_chunk(lua_State *L, const char *path)
{
	LoadCtx *ctx = g_load_ctx;
	int rc;

	load_stack_push(ctx, path);
	rc = luaL_loadfile(L, path);
	if (rc == LUA_OK)
		rc = lua_pcall(L, 0, 0, 0);
	load_stack_pop(ctx);
	return rc;
}

static int
lua_include(lua_State *L)
{
	const char *arg = luaL_checkstring(L, 1);
	char *path = resolve_include_path(arg);
	const char *msg;
	int rc;

	if (!path)
		return luaL_error(L, "config: out of memory");
	if (access(path, R_OK) != 0) {
		int err = errno;

		free(path);
		return luaL_error(L, "config: cannot include \"%s\": %s", arg,
				strerror(err));
	}
	if (g_load_ctx && !strvec_has(&g_load_ctx->files, path))
		strvec_push(&g_load_ctx->files, path);
	rc = load_chunk(L, path);
	free(path);
	if (rc != LUA_OK) {
		msg = lua_tostring(L, -1);
		if (!msg)
			msg = "unknown error";
		lua_pushfstring(L, "config: %s", msg);
		return lua_error(L);
	}
	return 0;
}

static int
cmp_strp(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static int
lua_include_dir(lua_State *L)
{
	const char *arg = luaL_checkstring(L, 1);
	char *dir = resolve_include_path(arg);
	DIR *dp;
	struct dirent *de;
	StrVec names = {0};
	size_t i;
	int err;

	if (!dir)
		return luaL_error(L, "config: out of memory");
	dp = opendir(dir);
	if (!dp) {
		err = errno;
		free(dir);
		return luaL_error(L,
				"config: cannot include directory \"%s\": %s", arg,
				strerror(err));
	}
	while ((de = readdir(dp))) {
		size_t len = strlen(de->d_name);
		char *full;
		struct stat st;

		if (de->d_name[0] == '.' || len <= 4
				|| strcmp(de->d_name + len - 4, ".lua") != 0)
			continue;
		full = join_path(dir, de->d_name);
		if (!full)
			continue;
		if (stat(full, &st) == 0 && S_ISREG(st.st_mode))
			strvec_push(&names, de->d_name);
		free(full);
	}
	closedir(dp);
	qsort(names.v, names.n, sizeof(*names.v), cmp_strp);
	if (g_load_ctx && !strvec_has(&g_load_ctx->dirs, dir))
		strvec_push(&g_load_ctx->dirs, dir);

	for (i = 0; i < names.n; i++) {
		char *full = join_path(dir, names.v[i]);
		int rc;

		if (!full) {
			strvec_free(&names);
			free(dir);
			return luaL_error(L, "config: out of memory");
		}
		if (!strvec_has(&g_load_ctx->files, full))
			strvec_push(&g_load_ctx->files, full);
		rc = load_chunk(L, full);
		free(full);
		if (rc != LUA_OK) {
			const char *msg = lua_tostring(L, -1);

			if (!msg)
				msg = "unknown error";
			lua_pushfstring(L, "config: %s", msg);
			strvec_free(&names);
			free(dir);
			return lua_error(L);
		}
	}
	strvec_free(&names);
	free(dir);
	return 0;
}

static int
load_file(Config *c, const char *path)
{
	lua_State *L = luaL_newstate();
	LoadCtx ctx = {0};
	int rc;

	if (!L) {
		wlr_log(WLR_ERROR, "config: failed to create Lua state");
		return -1;
	}
	luaL_openlibs(L);
	lua_register(L, "include", lua_include);
	lua_register(L, "include_dir", lua_include_dir);

	g_load_ctx = &ctx;
	rc = load_chunk(L, path);
	g_load_ctx = NULL;
	if (rc != LUA_OK) {
		wlr_log(WLR_ERROR, "config: %s: %s", path, lua_tostring(L, -1));
		while (ctx.depth > 0)
			load_stack_pop(&ctx);
		free(ctx.stack);
		strvec_free(&ctx.files);
		strvec_free(&ctx.dirs);
		lua_close(L);
		return -1;
	}

	load_all(c, L);
	while (ctx.depth > 0)
		load_stack_pop(&ctx);
	free(ctx.stack);
	strvec_free(&g_included_files);
	strvec_free(&g_included_dirs);
	g_included_files = ctx.files;
	g_included_dirs = ctx.dirs;
	lua_close(L);
	return 0;
}

static char *
resolve_path(const char *path)
{
	const char *env;
	const char *xdg;
	char *candidate;
	size_t len;

	if (path && *path)
		return strdup(path);

	env = getenv("EVE_CONFIG");
	if (env && *env)
		return strdup(env);

	xdg = getenv("XDG_CONFIG_HOME");
	if (xdg && *xdg) {
		len = strlen(xdg) + sizeof("/eve/config.lua");
		candidate = malloc(len);
		if (!candidate)
			return NULL;
		snprintf(candidate, len, "%s/eve/config.lua", xdg);
		if (access(candidate, R_OK) == 0)
			return candidate;
		free(candidate);
	}

	env = getenv("HOME");
	if (env && *env) {
		len = strlen(env) + sizeof("/.config/loom/config.lua");
		candidate = malloc(len);
		if (!candidate)
			return NULL;
		snprintf(candidate, len, "%s/.config/loom/config.lua", env);
		if (access(candidate, R_OK) == 0)
			return candidate;
		free(candidate);
	}

	return NULL;
}

const char *
config_path(void)
{
	return g_config_path;
}

/* ------------------------------------------------------------------ */
/* automatic reload (inotify)                                          */
/* ------------------------------------------------------------------ */

#define WATCH_DEBOUNCE_MS 150

typedef struct {
	int wd;
	char *name; /* file name inside the watched directory, NULL = any */
} Watch;

static struct wl_event_source *g_watch_src;
static struct wl_event_source *g_watch_timer;
static int g_watch_fd = -1;
static Watch *g_watches;
static size_t g_nwatches, g_watchcap;
static void (*g_on_reload)(void);

static int
watch_store(int wd, char *name)
{
	size_t i;

	for (i = 0; i < g_nwatches; i++) {
		if (g_watches[i].wd == wd
				&& ((!g_watches[i].name && !name)
					|| (g_watches[i].name && name
						&& strcmp(g_watches[i].name, name) == 0))) {
			free(name);
			return 0;
		}
	}
	if (g_nwatches == g_watchcap) {
		size_t cap = g_watchcap ? g_watchcap * 2 : 8;
		Watch *grown = realloc(g_watches, cap * sizeof(*grown));

		if (!grown) {
			free(name);
			return -1;
		}
		g_watches = grown;
		g_watchcap = cap;
	}
	g_watches[g_nwatches].wd = wd;
	g_watches[g_nwatches].name = name;
	g_nwatches++;
	return 0;
}

/* Watch the directory containing path; returns 0 on success. */
static int
watch_add(const char *path)
{
	const char *slash = strrchr(path, '/');
	char *dir;
	char *name;
	int wd;

	if (slash) {
		size_t dlen = (size_t)(slash - path);
		dir = malloc(dlen + 2);
		if (!dir)
			return -1;
		if (dlen == 0) {
			dir[0] = '/';
			dir[1] = '\0';
		} else {
			memcpy(dir, path, dlen);
			dir[dlen] = '\0';
		}
		name = strdup(slash + 1);
	} else {
		dir = strdup(".");
		name = strdup(path);
	}
	if (!dir || !name) {
		free(dir);
		free(name);
		return -1;
	}

	/* the directory is watched, not the file: editors usually save by
	 * writing a temporary file and renaming it over the original */
	wd = inotify_add_watch(g_watch_fd, dir,
			IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE);
	free(dir);
	if (wd < 0) {
		wlr_log(WLR_ERROR, "config: cannot watch %s: %s", path,
				strerror(errno));
		free(name);
		return -1;
	}

	return watch_store(wd, name);
}

/* Watch every change in a directory (used by include_dir). */
static int
watch_add_any(const char *dir)
{
	int wd = inotify_add_watch(g_watch_fd, dir,
			IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE);

	if (wd < 0) {
		wlr_log(WLR_ERROR, "config: cannot watch %s: %s", dir,
				strerror(errno));
		return -1;
	}
	return watch_store(wd, NULL);
}

static void
watch_add_file(const char *path)
{
	char *real;

	if (watch_add(path) != 0)
		return;
	real = realpath(path, NULL);
	if (real) {
		if (strcmp(real, path) != 0)
			watch_add(real);
		free(real);
	}
}

static void
watch_add_directory(const char *dir)
{
	char *real;

	if (watch_add_any(dir) != 0)
		return;
	real = realpath(dir, NULL);
	if (real) {
		if (strcmp(real, dir) != 0)
			watch_add_any(real);
		free(real);
	}
}

static void
watch_clear(void)
{
	size_t i, j;

	for (i = 0; i < g_nwatches; i++) {
		int seen = 0;

		for (j = 0; j < i; j++)
			if (g_watches[j].wd == g_watches[i].wd)
				seen = 1;
		if (!seen)
			inotify_rm_watch(g_watch_fd, g_watches[i].wd);
		free(g_watches[i].name);
	}
	g_nwatches = 0;
}

static void
watch_rebuild(void)
{
	size_t i;

	if (g_watch_fd < 0)
		return;
	watch_clear();
	if (!g_config_path)
		return;
	watch_add_file(g_config_path);
	for (i = 0; i < g_included_files.n; i++)
		watch_add_file(g_included_files.v[i]);
	for (i = 0; i < g_included_dirs.n; i++)
		watch_add_directory(g_included_dirs.v[i]);
}

static int
watch_timer_cb(void *data)
{
	(void)data;
	if (g_on_reload)
		g_on_reload();
	return 0;
}

static int
watch_fd_cb(int fd, uint32_t mask, void *data)
{
	union {
		char buf[4096];
		struct inotify_event align;
	} u;
	int hit = 0;
	ssize_t len;

	(void)mask;
	(void)data;

	for (;;) {
		char *p;

		len = read(fd, u.buf, sizeof(u.buf));
		if (len <= 0)
			break; /* EAGAIN: drained */

		for (p = u.buf; p < u.buf + len; ) {
			const struct inotify_event *ev = (const struct inotify_event *)p;
			size_t i;

			if (ev->len > 0) {
				for (i = 0; i < g_nwatches; i++) {
					if (ev->wd == g_watches[i].wd
							&& (!g_watches[i].name
								|| strcmp(ev->name, g_watches[i].name) == 0))
						hit = 1;
				}
			}
			p += sizeof(*ev) + ev->len;
		}
	}

	/* coalesce bursts of events (truncate + write, temp file + rename) */
	if (hit && g_watch_timer)
		wl_event_source_timer_update(g_watch_timer, WATCH_DEBOUNCE_MS);
	return 0;
}

void
config_watch_start(struct wl_event_loop *loop, void (*on_reload)(void))
{
	if (!g_config_path || g_watch_fd >= 0 || !loop)
		return;

	g_watch_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (g_watch_fd < 0) {
		wlr_log(WLR_ERROR, "config: inotify unavailable: %s", strerror(errno));
		return;
	}

	g_on_reload = on_reload;
	/* config.lua and every included file (or include_dir) are watched;
	 * symlinked configs are watched at both the link and its target */
	watch_rebuild();

	g_watch_timer = wl_event_loop_add_timer(loop, watch_timer_cb, NULL);
	g_watch_src = wl_event_loop_add_fd(loop, g_watch_fd, WL_EVENT_READABLE,
			watch_fd_cb, NULL);
	if (g_nwatches == 0 || !g_watch_timer || !g_watch_src) {
		wlr_log(WLR_ERROR, "config: automatic reload disabled");
		config_watch_stop();
		return;
	}
	wlr_log(WLR_INFO, "config: watching %s for changes", g_config_path);
}

void
config_watch_stop(void)
{
	size_t i;

	if (g_watch_src)
		wl_event_source_remove(g_watch_src);
	if (g_watch_timer)
		wl_event_source_remove(g_watch_timer);
	g_watch_src = NULL;
	g_watch_timer = NULL;
	if (g_watch_fd >= 0)
		close(g_watch_fd);
	g_watch_fd = -1;
	for (i = 0; i < g_nwatches; i++)
		free(g_watches[i].name);
	free(g_watches);
	g_watches = NULL;
	g_nwatches = 0;
	g_watchcap = 0;
	g_on_reload = NULL;
}

void
config_set_actions(const Action *actions, size_t count)
{
	g_actions = actions;
	g_nactions = count;
}

void
config_init(const char *path)
{
	Config fresh;

	config_defaults(&fresh);
	g_config_path = resolve_path(path);
	if (!g_config_path) {
		wlr_log(WLR_ERROR,
				"config: ~/.config/loom/config.lua not found; using built-in defaults");
		config = fresh;
		return;
	}

	if (load_file(&fresh, g_config_path) != 0) {
		wlr_log(WLR_ERROR, "config: could not load %s; using built-in defaults",
				g_config_path);
		free_contents(&fresh);
		config_defaults(&config);
		return;
	}

	config = fresh;
	wlr_log(WLR_INFO, "config: loaded %s", g_config_path);
}

int
config_reload(void)
{
	Config fresh;
	Config old;

	if (!g_config_path) {
		wlr_log(WLR_ERROR, "config: no config file to reload");
		return -1;
	}

	config_defaults(&fresh);
	if (load_file(&fresh, g_config_path) != 0) {
		free_contents(&fresh);
		return -1;
	}

	old = config;
	config = fresh;
	free_contents(&old);
	watch_rebuild();

	wlr_log(WLR_INFO, "config: reloaded %s", g_config_path);
	return 0;
}
