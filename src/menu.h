/*
 * Pop-up menu: the former standalone wlmenu launcher, now part of the
 * compositor.
 *
 * The menu opens with its top-left corner under the cursor and is drawn with
 * wlr_scene rectangles and pre-rendered text buffers (titlebar_text.c).  While
 * it is open it takes over the keyboard and the pointer: loom.c routes the
 * events here instead of to the clients (see keypress/motionnotify/buttonpress/
 * axisnotify).  The content comes from the global table `menu` of config.lua
 * (Config.menu); the menu keeps a private copy of what it needs, so a config
 * reload only has to close it.
 *
 * This file knows nothing about loom's Client type: everything that needs the
 * compositor (list of windows, closing a window, starting a program) goes
 * through MenuHost.
 */
#ifndef EVE_MENU_H
#define EVE_MENU_H

#include <stdint.h>

#include <wayland-server-core.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>
#include <xkbcommon/xkbcommon.h>

typedef struct {
	/* The "close window" item was chosen: let the user point at a window and
	 * close it.  Called after the menu has been closed. */
	void (*pick_window)(void);
	/* Start a program: `command` is run by /bin/sh -c. */
	void (*launch)(const char *command);
	/* The menu has just been closed (for any reason); optional. */
	void (*closed)(void);
} MenuHost;

/* Create the scene node of the menu under `parent` and the hover timer. */
void menu_init(struct wl_event_loop *loop, struct wlr_scene_tree *parent,
		const MenuHost *host);
/* Free everything; the scene tree itself is left to the caller. */
void menu_finish(void);

int menu_is_open(void);
/* Open the menu with its top-left corner at (x, y), layout coordinates, kept
 * inside `mon` (the monitor box).  Does nothing if the config has no menu. */
void menu_open(int x, int y, const struct wlr_box *mon);
void menu_close(void);

/* Keyboard: returns 1 if the key means something to the menu.  Printable
 * characters are passed separately as UTF-8 via menu_text(), which updates the
 * filter of the focused panel. */
int menu_key(xkb_keysym_t sym);
int menu_text(const char *text);
/* Whether holding the key should repeat it (cursor movement). */
int menu_key_repeats(xkb_keysym_t sym);
/* Pointer, in layout coordinates. */
void menu_motion(double x, double y);
void menu_button(uint32_t button, int pressed);
/* Mark the button that opened the menu as "held": the menu stays open while
 * it is down and activation happens on its release.  Called by the compositor
 * right after a mouse binding opened the menu. */
void menu_set_hold(uint32_t button);
void menu_axis(double delta);

#endif /* EVE_MENU_H */
