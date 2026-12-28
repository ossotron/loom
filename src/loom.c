/*
 * See LICENSE file for copyright and license details.
 */
#include <dirent.h>
#include <fcntl.h>
#include <getopt.h>
#include <string.h>
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/session.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_drm.h>
#include <wlr/types/wlr_export_dmabuf_v1.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_output_power_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/xcursor.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>
#include <wlr/util/region.h>
#include <xkbcommon/xkbcommon.h>
#ifdef XWAYLAND
#include <wlr/xwayland.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>
#endif
/* tablet-input */
#include <wlr/types/wlr_tablet_pad.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>
/* tablet-input end */

#include "util.h"
#include "luaconfig.h"
#include "configmacros.h"
#include "titlebar_text.h"
#include "menu.h"

/* macros */
#define MAX(A, B)               ((A) > (B) ? (A) : (B))
#define MIN(A, B)               ((A) < (B) ? (A) : (B))
#define CLEANMASK(mask)         (mask & ~WLR_MODIFIER_CAPS)
#define VISIBLEON(C, M)         ((M) && (C)->mon == (M) && ((C)->tags & (M)->tagset[(M)->seltags]))
#define LENGTH(X)               (sizeof X / sizeof X[0])
#define END(A)                  ((A) + LENGTH(A))
#define MAX_TAGS                31
#define TAGMASK                 ((1u << TAGCOUNT) - 1)
#define LISTEN(E, L, H)         wl_signal_add((E), ((L)->notify = (H), (L)))
#define LISTEN_STATIC(E, H)     do { struct wl_listener *_l = ecalloc(1, sizeof(*_l)); _l->notify = (H); wl_signal_add((E), _l); } while (0)

/* enums */
enum { SnapLeft, SnapRight, SnapTop, SnapBottom,
       SnapTopLeft, SnapTopRight, SnapBottomLeft, SnapBottomRight }; /* labwc-style keybind snap positions */
enum { XDGShell, LayerShell, X11 }; /* client types */
enum { TitleUnfocused, TitleFocused, TitleUrgent }; /* border/titlebar colour state */
enum { LyrBg, LyrBottom, LyrClient, LyrFloat, LyrTop, LyrFS, LyrOverlay, LyrBlock, NUM_LAYERS }; /* scene layers */

typedef struct Monitor Monitor;
typedef struct {
	/* Must keep this field first */
	unsigned int type; /* XDGShell or X11* */

	Monitor *mon;
	struct wlr_scene_tree *scene;

  struct wlr_scene_rect *inner_border[4]; /* inner top, bottom, left, right */
  struct wlr_scene_rect *middle_border[4]; /* middle top, bottom, left, right */
  struct wlr_scene_rect *outer_border[4]; /* outer top, bottom, left, right */

	struct wlr_scene_tree *scene_surface;
	struct wl_list link;
	struct wl_list flink;
	struct wlr_box geom; /* layout-relative, includes border */
	struct wlr_box prev; /* layout-relative, includes border */
	struct wlr_box bounds; /* only width and height are used */
	union {
		struct wlr_xdg_surface *xdg;
		struct wlr_xwayland_surface *xwayland;
	} surface;
	struct wlr_xdg_toplevel_decoration_v1 *decoration;
	struct wl_listener commit;
	struct wl_listener map;
	struct wl_listener maximize;
	struct wl_listener unmap;
	struct wl_listener destroy;
	struct wl_listener set_title;
	struct wl_listener fullscreen;
	struct wl_listener set_decoration_mode;
	struct wl_listener destroy_decoration;
#ifdef XWAYLAND
	struct wl_listener activate;
	struct wl_listener associate;
	struct wl_listener dissociate;
	struct wl_listener configure;
	struct wl_listener set_hints;
#endif
	unsigned int bw;
  unsigned int ibw;  // inner border width
  unsigned int mbw;  // middle border width
  unsigned int obw;  // outer border width
  unsigned int th;   // titlebar height (0 = no titlebar)
  struct wlr_scene_rect *title_bg;      /* titlebar background */
  struct wlr_scene_rect *title_tab_border[3][3]; /* outer/middle/inner; top/left/right */
  int title_tab_world, title_tab_px, title_tab_h, title_tab_pad;
  struct wlr_scene_buffer *title_text;  /* titlebar title text */
  int title_state;                      /* TitleUnfocused/Focused/Urgent */
  int title_dirty;                      /* title text has to be redrawn */
  int title_nat_w, title_avail_w;       /* widths used by the last redraw */
  struct wlr_scene_buffer *title_right; /* titlebar right text: window age */
  char title_label[64];                 /* left text drawn last time */
  char age_str[16];                     /* right text drawn last time */
  int right_w;                          /* width of the right text buffer */
  uint64_t born_ms;                     /* when the window was mapped */
  int pid;                              /* process behind the window */
  char fg_name[32];                     /* foreground program of its terminal */
	uint32_t tags;
	int isurgent, isfullscreen, isfakefullscreen;
	uint32_t resize; /* configure serial of a pending resize */
	/* infinite_canvas */
	int saved_cx, saved_cy;
	int saved_cw, saved_ch;
	int was_on_canvas;
	int home_cx, home_cy; /* pan value in effect when this window was placed */
	/* infinite_canvas_end */
	/* animation: inertia glide after a fling */
	int gliding;
	double glide_vx, glide_vy; /* px/s, world units */
	double glide_ax, glide_ay; /* sub-pixel remainder */
	uint64_t glide_last_ms;
	/* animation end */
	/* animation: eased follow of the pointer while dragging / snapping */
	int dragging;              /* geom eases toward (drag_tx, drag_ty) */
	int drag_tx, drag_ty;      /* where the pointer (after snapping) wants the window */
	double drag_rx, drag_ry;   /* sub-pixel remainder */
	uint64_t drag_last_ms;
	/* animation end */
	/* animation: eased interactive resize */
	int rs_active;
	double rs_cx, rs_cy, rs_cw, rs_ch; /* size/position currently shown */
	struct wlr_box rs_tgt, rs_applied;
	uint64_t rs_last_ms;
	/* animation end */
	/* animation: last committed buffer, kept for the close animation */
	struct wlr_buffer *last_buf;
	/* animation end */
} Client;

/* infinite_canvas */
typedef struct {
	int cx, cy;
	int saved_cx, saved_cy;
} CanvasOffset;
/* infinite_canvas_end */

typedef struct {
	struct wlr_keyboard_group *wlr_group;

	int nsyms;
	const xkb_keysym_t *keysyms; /* invalid if nsyms == 0 */
	uint32_t mods; /* invalid if nsyms == 0 */
	int menu_repeat; /* the repeating key belongs to the pop-up menu */
	struct wl_event_source *key_repeat_source;

	struct wl_listener modifiers;
	struct wl_listener key;
	struct wl_listener destroy;
} KeyboardGroup;

typedef struct {
	/* Must keep this field first */
	unsigned int type; /* LayerShell */

	Monitor *mon;
	struct wlr_scene_tree *scene;
	struct wlr_scene_tree *popups;
	struct wlr_scene_layer_surface_v1 *scene_layer;
	struct wl_list link;
	int mapped;
	struct wlr_layer_surface_v1 *layer_surface;

	struct wl_listener destroy;
	struct wl_listener unmap;
	struct wl_listener surface_commit;
} LayerSurface;

typedef struct {
	struct wl_list link;
	char name[64];
	unsigned int seltags;
	uint32_t tagset[2];
	CanvasOffset *canvas;
	double zoom_scale;
	double zoom_target;
	double zoom_pan_x;
	double zoom_pan_y;
} MonitorState;

struct Monitor {
	struct wl_list link;
	struct wlr_output *wlr_output;
	struct wlr_scene_output *scene_output;
	struct wlr_scene_rect *fullscreen_bg; /* See createmon() for info */
	struct wl_listener frame;
	struct wl_listener destroy;
	struct wl_listener request_state;
	struct wl_listener destroy_lock_surface;
	struct wlr_session_lock_surface_v1 *lock_surface;
	struct wlr_box m; /* monitor area, layout-relative */
	struct wlr_box w; /* window area, layout-relative */
	struct wl_list layers[4]; /* LayerSurface.link */
	unsigned int seltags;
	uint32_t tagset[2];
	int gamma_lut_changed;
	int asleep;
	/* infinite_canvas */
	CanvasOffset *canvas;
	/* infinite_canvas_end */
	/* zoom */
	double zoom_scale;
	double zoom_target;
	double zoom_pan_x, zoom_pan_y;
	double zoom_anchor_fx, zoom_anchor_fy;
	double zoom_anchor_lx, zoom_anchor_ly;
	double zoom_anim_t;
	double zoom_start_scale;
	double zoom_start_pan_x, zoom_start_pan_y;
	int zoom_popups_dirty;
	/* zoom end */
	/* animation: smooth pan (focus/center/home) and canvas fling */
	int pan_active, pan_tag;
	int pan_total_x, pan_total_y;
	int pan_applied_x, pan_applied_y;
	uint64_t pan_start_ms; /* 0 = starts on the next frame */
	int fling_active, fling_tag;
	double fling_vx, fling_vy; /* px/s, world units */
	double fling_ax, fling_ay;
	uint64_t fling_last_ms;
	int cdrag_tag;             /* eased canvas drag: tag the pending pan belongs to */
	double cdrag_x, cdrag_y;   /* pan still to be applied (world px) */
	double cdrag_rx, cdrag_ry; /* sub-pixel remainder */
	uint64_t cdrag_last_ms;
	/* animation end */
};

typedef struct {
	struct wlr_pointer_constraint_v1 *constraint;
	struct wl_listener destroy;
} PointerConstraint;

typedef struct {
	struct wlr_scene_tree *scene;

	struct wlr_session_lock_v1 *lock;
	struct wl_listener new_surface;
	struct wl_listener unlock;
	struct wl_listener destroy;
} SessionLock;

/* function declarations */
static void applybounds(Client *c, struct wlr_box *bbox);
static void applyrules(Client *c);
static void arrange(Monitor *m);
static void arrangelayer(Monitor *m, struct wl_list *list,
		struct wlr_box *usable_area, int exclusive);
static void arrangelayers(Monitor *m);
static void axisnotify(struct wl_listener *listener, void *data);
static void buttonpress(struct wl_listener *listener, void *data);
static void chvt(const Arg *arg);
static void checkidleinhibitor(struct wlr_surface *exclude);
static void cleanup(void);
static void cleanupmon(struct wl_listener *listener, void *data);
static void cleanuplisteners(void);
static void closemon(Monitor *m);
static void commitlayersurfacenotify(struct wl_listener *listener, void *data);
static void commitnotify(struct wl_listener *listener, void *data);
static void commitpopup(struct wl_listener *listener, void *data);
static void createdecoration(struct wl_listener *listener, void *data);
static void createidleinhibitor(struct wl_listener *listener, void *data);
static void createkeyboard(struct wlr_keyboard *keyboard);
static KeyboardGroup *createkeyboardgroup(void);
static void createlayersurface(struct wl_listener *listener, void *data);
static void createlocksurface(struct wl_listener *listener, void *data);
static void createmon(struct wl_listener *listener, void *data);
static void createnotify(struct wl_listener *listener, void *data);
static void createpointer(struct wlr_pointer *pointer);
static void createpointerconstraint(struct wl_listener *listener, void *data);
static void createpopup(struct wl_listener *listener, void *data);
static void cursorconstrain(struct wlr_pointer_constraint_v1 *constraint);
static void cursorframe(struct wl_listener *listener, void *data);
static void cursorwarptohint(void);
static void destroydecoration(struct wl_listener *listener, void *data);
static void destroydragicon(struct wl_listener *listener, void *data);
static void destroyidleinhibitor(struct wl_listener *listener, void *data);
static void destroylayersurfacenotify(struct wl_listener *listener, void *data);
static void destroylock(SessionLock *lock, int unlocked);
static void destroylocksurface(struct wl_listener *listener, void *data);
static void destroynotify(struct wl_listener *listener, void *data);
static void destroypointerconstraint(struct wl_listener *listener, void *data);
static void destroysessionlock(struct wl_listener *listener, void *data);
static void destroykeyboardgroup(struct wl_listener *listener, void *data);
static Monitor *dirtomon(enum wlr_direction dir);
static void focusclient(Client *c, int lift);
static void focusmon(const Arg *arg);
static void focusstack(const Arg *arg);
static void focusdir(const Arg *arg);
static Client *focustop(Monitor *m);
static void fullscreennotify(struct wl_listener *listener, void *data);
static void gpureset(struct wl_listener *listener, void *data);
static void handlesig(int signo);
static void inputdevice(struct wl_listener *listener, void *data);
static int keybinding(uint32_t mods, xkb_keysym_t sym);
static void keypress(struct wl_listener *listener, void *data);
static void keypressmod(struct wl_listener *listener, void *data);
static int keyrepeat(void *data);
static void killclient(const Arg *arg);
static void menuopen(const Arg *arg);
static void shellcmd(const Arg *arg);
static int killpick;            /* "close window": waiting for a click on a window */
static Client *killpick_hover;  /* the window under the pointer, highlighted */
static void killpick_button(uint32_t button, int pressed);
static void killpick_end(void);
static int keyboard_on_client(void);
/* A window that has just opened keeps the keyboard focus until the pointer has
 * been over it, or a click / key binding moves the focus; until then the
 * pointer wandering over other windows or the desktop does not take it away. */
static Client *focus_hold;

/* A wallpaper (background layer) is the desktop: clicks on it are root clicks. */
static int
layer_is_wallpaper(const LayerSurface *l)
{
	return l && l->layer_surface->current.layer == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
}
static int menukeypress(KeyboardGroup *group, struct wlr_keyboard_key_event *event,
		const xkb_keysym_t *syms, int nsyms, uint32_t mods);
static void locksession(struct wl_listener *listener, void *data);
static void mapnotify(struct wl_listener *listener, void *data);
static void maximizenotify(struct wl_listener *listener, void *data);
static void motionabsolute(struct wl_listener *listener, void *data);
static void motionnotify(uint32_t time, struct wlr_input_device *device, double sx,
		double sy, double sx_unaccel, double sy_unaccel);
static void motionrelative(struct wl_listener *listener, void *data);
static void moveresize(const Arg *arg);
static void outputmgrapply(struct wl_listener *listener, void *data);
static void outputmgrapplyortest(struct wlr_output_configuration_v1 *config, int test);
static void outputmgrtest(struct wl_listener *listener, void *data);
static void pointerfocus(Client *c, struct wlr_surface *surface,
		double sx, double sy, uint32_t time);
static void printstatus(void);
static void powermgrsetmode(struct wl_listener *listener, void *data);
static void quit(const Arg *arg);
static void rendermon(struct wl_listener *listener, void *data);
static void requestdecorationmode(struct wl_listener *listener, void *data);
static void requeststartdrag(struct wl_listener *listener, void *data);
static void requestmonstate(struct wl_listener *listener, void *data);
static void resize(Client *c, struct wlr_box geo, int interact);
static void run(char *startup_cmd);
static void setcursor(struct wl_listener *listener, void *data);
static void setcursorshape(struct wl_listener *listener, void *data);
static void setfullscreen(Client *c, int fullscreen);
static void setmon(Client *c, Monitor *m, uint32_t newtags);
static void setpsel(struct wl_listener *listener, void *data);
static void setsel(struct wl_listener *listener, void *data);
static void setup(void);
static void spawn(const Arg *arg);
static void startdrag(struct wl_listener *listener, void *data);
static void tag(const Arg *arg);
static void tagmon(const Arg *arg);
static void togglefullscreen(const Arg *arg);
static void togglefakefullscreen(const Arg *arg) __attribute__((unused));
static void snaptoposition(const Arg *arg) __attribute__((unused));
static void toggletag(const Arg *arg);
static void toggleview(const Arg *arg);
static void unlocksession(struct wl_listener *listener, void *data);
static void unmaplayersurfacenotify(struct wl_listener *listener, void *data);
static void unmapnotify(struct wl_listener *listener, void *data);
static void updatemons(struct wl_listener *listener, void *data);
static void updatetitle(struct wl_listener *listener, void *data);
static void urgent(struct wl_listener *listener, void *data);
static void view(const Arg *arg);
static void virtualkeyboard(struct wl_listener *listener, void *data);
static void virtualpointer(struct wl_listener *listener, void *data);
static void swipe_begin(struct wl_listener *listener, void *data);
static void swipe_update(struct wl_listener *listener, void *data);
static void swipe_end(struct wl_listener *listener, void *data);
static void pinch_begin(struct wl_listener *listener, void *data);
static void pinch_update(struct wl_listener *listener, void *data);
static void pinch_end(struct wl_listener *listener, void *data);
static uint64_t eve_monotonic_ms(void);
static Monitor *xytomon(double x, double y);
static void xytonode(double x, double y, struct wlr_surface **psurface,
		Client **pc, LayerSurface **pl, double *nx, double *ny);
/* infinite_canvas */
static int getcurrenttag(Monitor *m);
static void canvas_move_window(Client *c, int x, int y);
static void snap_edges(Client *c, Monitor *m, int *nx, int *ny);
/* sticky-snap state of the window being dragged (reset when a grab starts) */
static int snap_stuck_x, snap_stuck_y, snap_pos_x, snap_pos_y;
static void resize_magnetically(Client *c, Monitor *m, struct wlr_box *geo);
static void homecanvas(const Arg *arg);
static void teleportcanvas(const Arg *arg);
static void movecanvas(const Arg *arg);
static void movewinbykeys(const Arg *arg) __attribute__((unused));
static void resizewinbykeys(const Arg *arg) __attribute__((unused));
static void movecanvasmouse(const Arg *arg);
static void centerwindow(const Arg *arg);
static void bringintoview(Client *c);
static void save_canvas_positions(Monitor *m);
static void restore_canvas_positions(Monitor *m);
/* infinite_canvas_end */
/* animation */
static void anim_frame(Monitor *m);
static void drag_follow(Client *c, int x, int y);
static void drag_frame(Monitor *m, uint64_t now);
static void cdrag_frame(Monitor *m, uint64_t now);
static void resize_follow(Client *c, struct wlr_box geo);
static void rs_frame(Monitor *m, uint64_t now);
static void anim_cancel(Monitor *m);
static void canvas_shift(Monitor *m, int dx, int dy);
static void canvas_pan_request(Monitor *m, int dx, int dy);
static void vtrack_reset(void);
static void vtrack_add(double x, double y);
static int vtrack_velocity(double *vx, double *vy);
static void glide_start(Client *c, double vx, double vy);
static void fling_start(Monitor *m, double vx, double vy);
static void start_close_animation(Client *c);
static void ghosts_drop(Monitor *m);
/* animation end */
/* statefile */
static void statefile_update(void);
/* statefile end */
/* zoom */
static void zoom(const Arg *arg);
static void zoomreset(const Arg *arg);
static void zoomoverview(const Arg *arg);
static void zoom_to_anchor(Monitor *m, double target, double fx, double fy,
		double lx, double ly);
static void zoom_apply(Monitor *m);
static void zoom_update_scene_client(Client *c);
static void zoom_scale_buffers(struct wlr_scene_buffer *buf, int sx, int sy, void *data);
static void client_apply_decoration(Client *c, int enabled);
static void client_set_state(Client *c, int state);
static void titlebar_create(Client *c);
static void titlebar_set_state(Client *c, int state);
static void titlebar_update_text(Client *c);
static void titlebar_layout(Client *c, double s, int bw_pos);
static int titlebar_is_tab(const Client *c);
static int titlebar_tab_hit(const Client *c, double x, double y);
static void zoom_frame(Monitor *m);
static void popup_zoom_commit(struct wl_listener *listener, void *data);
static void popup_zoom_destroy(struct wl_listener *listener, void *data);
/* zoom end */
/* spawnregion */
static void spawnregion(const Arg *arg);
static void spawnregion_update_rect(void);
static void spawnregion_finish(void);
static void spawnregion_cancel(void);
/* spawnregion_end */
/* tablet-input */
static void createtablet(struct wlr_input_device *device);
static void destroytablet(struct wl_listener *listener, void *data);
static void destroytabletpad(struct wl_listener *listener, void *data);
static void destroytabletsurfacenotify(struct wl_listener *listener, void *data);
static void destroytablettool(struct wl_listener *listener, void *data);
static void tablettoolmotion(struct wlr_tablet_v2_tablet_tool *tool, bool change_x, bool change_y, double x, double y, double dx, double dy);
static void tablettoolproximity(struct wl_listener *listener, void *data);
static void tabletpadbutton(struct wl_listener *listener, void *data);
static void tablettoolaxis(struct wl_listener *listener, void *data);
static void tablettoolbutton(struct wl_listener *listener, void *data);
static void tablettooltip(struct wl_listener *listener, void *data);
/* tablet-input end */

/* variables */
static pid_t child_pid = -1;
static int locked;
static void *exclusive_focus;
static struct wl_display *dpy;
static struct wl_event_loop *event_loop;
static struct wlr_backend *backend;
static struct wlr_scene *scene;
static struct wlr_scene_tree *layers[NUM_LAYERS];
static struct wlr_scene_tree *drag_icon;
/* Map from ZWLR_LAYER_SHELL_* constants to Lyr* enum */
static const int layermap[] = { LyrBg, LyrBottom, LyrTop, LyrOverlay };
static struct wlr_renderer *drw;
static struct wlr_allocator *alloc;
static struct wlr_compositor *compositor;
static struct wlr_session *session;

/* tablet-input */
static struct wlr_tablet_manager_v2 *tablet_mgr;
static struct wlr_tablet_v2_tablet *tablet = NULL;
static struct wlr_tablet_v2_tablet_tool *tablet_tool = NULL;
static struct wlr_tablet_v2_tablet_pad *tablet_pad = NULL;
static struct wlr_surface *tablet_curr_surface = NULL;
static struct wl_listener destroy_tablet_surface_listener = {.notify = destroytabletsurfacenotify};

static struct wl_listener tablet_device_destroy = {.notify = destroytablet};
static struct wl_listener tablet_pad_destroy = {.notify = destroytabletpad};
static struct wl_listener tablet_pad_button = {.notify = tabletpadbutton};
static struct wl_listener tablet_tool_axis = {.notify = tablettoolaxis};
static struct wl_listener tablet_tool_button = {.notify = tablettoolbutton};
static struct wl_listener tablet_tool_destroy = {.notify = destroytablettool};
static struct wl_listener tablet_tool_proximity = {.notify = tablettoolproximity};
static struct wl_listener tablet_tool_tip = {.notify = tablettooltip};
/* tablet-input end */

static struct wlr_xdg_shell *xdg_shell;
static struct wlr_xdg_activation_v1 *activation;
static struct wlr_xdg_decoration_manager_v1 *xdg_decoration_mgr;
static struct wl_list clients; /* client order */
static struct wl_list fstack;  /* focus order */
static struct wlr_idle_notifier_v1 *idle_notifier;
static struct wlr_idle_inhibit_manager_v1 *idle_inhibit_mgr;
static struct wlr_layer_shell_v1 *layer_shell;
static struct wlr_output_manager_v1 *output_mgr;
static struct wlr_virtual_keyboard_manager_v1 *virtual_keyboard_mgr;
static struct wlr_virtual_pointer_manager_v1 *virtual_pointer_mgr;
static struct wlr_cursor_shape_manager_v1 *cursor_shape_mgr;
static struct wlr_output_power_manager_v1 *power_mgr;

static struct wlr_pointer_constraints_v1 *pointer_constraints;
static struct wlr_relative_pointer_manager_v1 *relative_pointer_mgr;
static struct wlr_pointer_constraint_v1 *active_constraint;

static struct wlr_cursor *cursor;
static struct wlr_xcursor_manager *cursor_mgr;

static struct wlr_scene_rect *root_bg;
static struct wlr_session_lock_manager_v1 *session_lock_mgr;
static struct wlr_scene_rect *locked_bg;
static struct wlr_session_lock_v1 *cur_lock;

static struct wlr_seat *seat;
static KeyboardGroup *kb_group;
static unsigned int cursor_mode;
static Client *grabc;
static int grabcx, grabcy; /* client-relative */
static struct wl_event_source *openanim_timer = NULL;
static struct wl_event_source *titlebar_timer = NULL;
static int titlebar_tick(void *data);
#define TITLEBAR_TICK_MS 500 /* how often age and foreground program are refreshed */
static int client_get_pid(Client *c);
static Client *openanim_client = NULL;
static uint64_t openanim_start_ms = 0;
static int openanim_running = 0;
/* zoom */
/* resizing from any edge or corner: which edges the grab moves, and the window
 * and pointer (world coordinates) as they were when the grab started */
enum { RE_L = 1, RE_R = 2, RE_T = 4, RE_B = 8 };
static int resize_edges = RE_R | RE_B;
static struct wlr_box resize_start_geo;
static double resize_start_cwx = 0.0;
static double resize_start_cwy = 0.0;
static int resize_snap_x_target = 0;
static int resize_snap_y_target = 0;
typedef struct {
	struct wl_list link;
	struct wl_listener commit;
	struct wl_listener destroy;
	Client *client;
	struct wlr_xdg_popup *popup;
	struct wlr_scene_node *node;
} PopupZoomData;
static struct wl_list popup_zoom_list;
/* zoom end */

/* infinite_canvas */
static int canvas_panning = 0;
static double canvas_pan_last_x = 0, canvas_pan_last_y = 0;
static float canvas_pan_multiplier = 1.0f;
static float canvas_pan_accum_x = 0.0f, canvas_pan_accum_y = 0.0f;
/* infinite_canvas_end */
/* animation */
static double canvas_pan_cum_x = 0.0, canvas_pan_cum_y = 0.0;
/* animation end */
/* spawnregion */
static int spawnregion_active = 0;
static double spawnregion_x1 = 0, spawnregion_y1 = 0;
static double spawnregion_x2 = 0, spawnregion_y2 = 0;
static struct wlr_scene_rect *spawnregion_rect = NULL;
static struct wlr_box pending_spawn_geo = {0};
static int has_pending_spawn_geo = 0;
/* spawn lock: no new window may be started until the previous one has been
 * mapped and its size chosen (otherwise holding the bind opens many windows) */
#define SPAWN_LOCK_TIMEOUT_MS 3000
static pid_t spawn_lock_pid = 0;
static uint64_t spawn_lock_start_ms = 0;
Client *waiting_geo_client = NULL;
/* spawnregion_end */

static struct wlr_output_layout *output_layout;
static struct wlr_box sgeom;
static struct wl_list mons;
static Monitor *selmon;
static struct wl_list savedstates;

/* touchpad gestures */
static struct wlr_pointer_gestures_v1 *pointer_gestures;
static int gesture_swipe_fingers;
static int gesture_pinch_fingers;
static double gesture_pinch_last_scale;


/* input devices tracked so trackpad settings can be reapplied on reload */
typedef struct {
	struct wl_list link;
	struct wlr_input_device *device;
	struct wl_listener destroy;
} InputDeviceConfig;
static struct wl_list input_devices;

/* global event handlers */
static struct wl_listener cursor_axis = {.notify = axisnotify};
static struct wl_listener cursor_button = {.notify = buttonpress};
static struct wl_listener cursor_frame = {.notify = cursorframe};
static struct wl_listener cursor_motion = {.notify = motionrelative};
static struct wl_listener cursor_motion_absolute = {.notify = motionabsolute};
static struct wl_listener cursor_swipe_begin = {.notify = swipe_begin};
static struct wl_listener cursor_swipe_update = {.notify = swipe_update};
static struct wl_listener cursor_swipe_end = {.notify = swipe_end};
static struct wl_listener cursor_pinch_begin = {.notify = pinch_begin};
static struct wl_listener cursor_pinch_update = {.notify = pinch_update};
static struct wl_listener cursor_pinch_end = {.notify = pinch_end};
static struct wl_listener gpu_reset = {.notify = gpureset};
static struct wl_listener layout_change = {.notify = updatemons};
static struct wl_listener new_idle_inhibitor = {.notify = createidleinhibitor};
static struct wl_listener new_input_device = {.notify = inputdevice};
static struct wl_listener new_virtual_keyboard = {.notify = virtualkeyboard};
static struct wl_listener new_virtual_pointer = {.notify = virtualpointer};
static struct wl_listener new_pointer_constraint = {.notify = createpointerconstraint};
static struct wl_listener new_output = {.notify = createmon};
static struct wl_listener new_xdg_toplevel = {.notify = createnotify};
static struct wl_listener new_xdg_popup = {.notify = createpopup};
static struct wl_listener new_xdg_decoration = {.notify = createdecoration};
static struct wl_listener new_layer_surface = {.notify = createlayersurface};
static struct wl_listener output_mgr_apply = {.notify = outputmgrapply};
static struct wl_listener output_mgr_test = {.notify = outputmgrtest};
static struct wl_listener output_power_mgr_set_mode = {.notify = powermgrsetmode};
static struct wl_listener request_activate = {.notify = urgent};
static struct wl_listener request_cursor = {.notify = setcursor};
static struct wl_listener request_set_psel = {.notify = setpsel};
static struct wl_listener request_set_sel = {.notify = setsel};
static struct wl_listener request_set_cursor_shape = {.notify = setcursorshape};
static struct wl_listener request_start_drag = {.notify = requeststartdrag};
static struct wl_listener start_drag = {.notify = startdrag};
static struct wl_listener new_session_lock = {.notify = locksession};

#ifdef XWAYLAND
static void activatex11(struct wl_listener *listener, void *data);
static void associatex11(struct wl_listener *listener, void *data);
static void configurex11(struct wl_listener *listener, void *data);
static void createnotifyx11(struct wl_listener *listener, void *data);
static void dissociatex11(struct wl_listener *listener, void *data);
static void sethints(struct wl_listener *listener, void *data);
static void xwaylandready(struct wl_listener *listener, void *data);
static struct wl_listener new_xwayland_surface = {.notify = createnotifyx11};
static struct wl_listener xwayland_ready = {.notify = xwaylandready};
static struct wlr_xwayland *xwayland;
#endif

/* zoom */
#define SCROLL_UP 0x14b
#define SCROLL_DOWN 0x14c
/* zoom end */

/* spawnregion */
static struct wlr_scene_rect *spawnregion_border[8] = {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL};
/* spawnregion end */

/* attempt to encapsulate suck into one file */
#include "client.h"

/* ------------------------------------------------------------------ */
/* runtime configuration                                               */
/* ------------------------------------------------------------------ */

static void applylibinputconfig(struct wlr_input_device *device);

/* set by -d: keeps debug logging across config reloads */
static int log_debug_forced;

static void
destroyinputdeviceconfig(struct wl_listener *listener, void *data)
{
	InputDeviceConfig *idc = wl_container_of(listener, idc, destroy);
	(void)data;
	wl_list_remove(&idc->link);
	wl_list_remove(&idc->destroy.link);
	free(idc);
}

static void
trackinputdevice(struct wlr_input_device *device)
{
	InputDeviceConfig *idc = ecalloc(1, sizeof(*idc));
	idc->device = device;
	idc->destroy.notify = destroyinputdeviceconfig;
	wl_signal_add(&device->events.destroy, &idc->destroy);
	wl_list_insert(&input_devices, &idc->link);
	applylibinputconfig(device);
}

static void
applylibinputconfig(struct wlr_input_device *device)
{
	InputDeviceConfig *idc;
	struct libinput_device *handle;

	if (!device) {
		wl_list_for_each(idc, &input_devices, link)
			applylibinputconfig(idc->device);
		return;
	}

	if (!wlr_input_device_is_libinput(device))
		return;
	handle = wlr_libinput_get_device_handle(device);
	if (!handle)
		return;

	if (libinput_device_config_tap_get_finger_count(handle) > 0) {
		libinput_device_config_tap_set_enabled(handle, tap_to_click
				? LIBINPUT_CONFIG_TAP_ENABLED : LIBINPUT_CONFIG_TAP_DISABLED);
		libinput_device_config_tap_set_drag_enabled(handle, tap_and_drag
				? LIBINPUT_CONFIG_DRAG_ENABLED : LIBINPUT_CONFIG_DRAG_DISABLED);
		libinput_device_config_tap_set_drag_lock_enabled(handle, drag_lock
				? LIBINPUT_CONFIG_DRAG_LOCK_ENABLED : LIBINPUT_CONFIG_DRAG_LOCK_DISABLED);
		libinput_device_config_tap_set_button_map(handle, button_map);
	}
	if (libinput_device_config_scroll_has_natural_scroll(handle))
		libinput_device_config_scroll_set_natural_scroll_enabled(handle,
				natural_scrolling);
	if (libinput_device_config_dwt_is_available(handle))
		libinput_device_config_dwt_set_enabled(handle, disable_while_typing
				? LIBINPUT_CONFIG_DWT_ENABLED : LIBINPUT_CONFIG_DWT_DISABLED);
	if (libinput_device_config_left_handed_is_available(handle))
		libinput_device_config_left_handed_set(handle, left_handed);
	if (libinput_device_config_middle_emulation_is_available(handle))
		libinput_device_config_middle_emulation_set_enabled(handle,
				middle_button_emulation ? LIBINPUT_CONFIG_MIDDLE_EMULATION_ENABLED
						: LIBINPUT_CONFIG_MIDDLE_EMULATION_DISABLED);
	if (libinput_device_config_scroll_get_methods(handle) !=
			LIBINPUT_CONFIG_SCROLL_NO_SCROLL)
		libinput_device_config_scroll_set_method(handle, scroll_method);
	if (libinput_device_config_click_get_methods(handle) !=
			LIBINPUT_CONFIG_CLICK_METHOD_NONE)
		libinput_device_config_click_set_method(handle, click_method);
	if (libinput_device_config_send_events_get_modes(handle))
		libinput_device_config_send_events_set_mode(handle, send_events_mode);
	if (libinput_device_config_accel_is_available(handle)) {
		libinput_device_config_accel_set_profile(handle, accel_profile);
		libinput_device_config_accel_set_speed(handle, accel_speed);
	}
}

static void
reloadkeymap(void)
{
	struct xkb_context *context;
	struct xkb_keymap *keymap;

	if (!kb_group)
		return;

	context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!context) {
		wlr_log(WLR_ERROR, "config: failed to create xkb context");
		return;
	}
	keymap = xkb_keymap_new_from_names(context, &xkb_rules,
			XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (keymap) {
		wlr_keyboard_set_keymap(&kb_group->wlr_group->keyboard, keymap);
		xkb_keymap_unref(keymap);
	} else {
		wlr_log(WLR_ERROR, "config: failed to compile keymap");
	}
	xkb_context_unref(context);
	wlr_keyboard_set_repeat_info(&kb_group->wlr_group->keyboard,
			repeat_rate, repeat_delay);
}


/* cursor: theme and size come from config.lua (cursortheme / cursorsize),
 * falling back to XCURSOR_THEME / XCURSOR_SIZE. Also exported to the
 * environment so XWayland and spawned clients use the same cursor. */
static char *cursor_cur_theme = NULL;
static int cursor_cur_size = 0;

static const char *
cursor_want_theme(void)
{
	return (config.cursortheme && *config.cursortheme)
		? config.cursortheme : getenv("XCURSOR_THEME");
}

static int
cursor_want_size(void)
{
	if (config.cursorsize > 0)
		return config.cursorsize;
	return getenv("XCURSOR_SIZE") ? atoi(getenv("XCURSOR_SIZE")) : 24;
}

static void
cursor_remember(void)
{
	const char *th = cursor_want_theme();
	char buf[16];

	free(cursor_cur_theme);
	cursor_cur_theme = th ? strdup(th) : NULL;
	cursor_cur_size = cursor_want_size();
	snprintf(buf, sizeof(buf), "%d", cursor_cur_size);
	setenv("XCURSOR_SIZE", buf, 1);
	if (th)
		setenv("XCURSOR_THEME", th, 1);
}

/* Reload the cursor theme on config reload, only if it actually changed. */
static void
cursor_reload(void)
{
	const char *th = cursor_want_theme();
	Monitor *m;

	if (!cursor_mgr)
		return;
	if (cursor_want_size() == cursor_cur_size
			&& ((!th && !cursor_cur_theme)
				|| (th && cursor_cur_theme && !strcmp(th, cursor_cur_theme))))
		return;
	cursor_remember();
	wlr_xcursor_manager_destroy(cursor_mgr);
	cursor_mgr = wlr_xcursor_manager_create(cursor_cur_theme, cursor_cur_size);
	wl_list_for_each(m, &mons, link)
		wlr_xcursor_manager_load(cursor_mgr, m->wlr_output->scale);
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
}

static void
applyconfig(void)
{
	Client *c;
	Monitor *m;
	int i;

	wlr_log_init(log_debug_forced ? WLR_DEBUG : log_level, NULL);

	cursor_reload();

	if (root_bg)
		wlr_scene_rect_set_color(root_bg, rootcolor);

	wl_list_for_each(m, &mons, link) {
		if (m->fullscreen_bg)
			wlr_scene_rect_set_color(m->fullscreen_bg, config.fullscreen_bg);
	}

	if (titlebar_font_load(titlebar_font) != 0)
		wlr_log(WLR_ERROR, "titlebar: cannot load font \"%s\"", titlebar_font);

	wl_list_for_each(c, &clients, link) {
		if (client_is_unmanaged(c))
			continue;
		client_apply_decoration(c, !c->isfullscreen);
		c->title_dirty = 1;
		if (c->isurgent)
			client_set_state(c, TitleUrgent);
		else if (c->mon && c == focustop(c->mon))
			client_set_state(c, TitleFocused);
		else
			client_set_state(c, TitleUnfocused);
		/* border width / titlebar height may have changed: re-lay out the
		 * window inside its (unchanged) outer geometry */
		resize(c, c->geom, 0);
	}

	reloadkeymap();
	applylibinputconfig(NULL);

	/* spawn region decorations are recreated with the new colors */
	if (spawnregion_rect) {
		wlr_scene_node_destroy(&spawnregion_rect->node);
		spawnregion_rect = NULL;
	}
	for (i = 0; i < 8; i++) {
		if (spawnregion_border[i]) {
			wlr_scene_node_destroy(&spawnregion_border[i]->node);
			spawnregion_border[i] = NULL;
		}
	}

	wl_list_for_each(m, &mons, link)
		arrange(m);
}

static void
reloadconfig(const Arg *arg)
{
	(void)arg;
	/* the open menu has copied strings out of the old configuration */
	menu_close();
	if (config_reload() == 0)
		applyconfig();
}

static int
reloadconfigsignal(int signo, void *data)
{
	(void)signo;
	(void)data;
	reloadconfig(NULL);
	return 0;
}

/* called by the inotify watcher in luaconfig.c after config.lua changed */
static void
reloadconfigwatch(void)
{
	wlr_log(WLR_INFO, "config: file changed, reloading");
	reloadconfig(NULL);
}

static const Action actions[] = {
	{ "spawn", spawn },
	{ "focusstack", focusstack },
	{ "focusdir", focusdir },
	{ "view", view },
	{ "toggleview", toggleview },
	{ "tag", tag },
	{ "toggletag", toggletag },
	{ "killclient", killclient },
	{ "togglefullscreen", togglefullscreen },
	{ "togglefakefullscreen", togglefakefullscreen },
	{ "snaptoposition", snaptoposition },
	{ "focusmon", focusmon },
	{ "tagmon", tagmon },
	{ "quit", quit },
	{ "homecanvas", homecanvas },
	{ "teleportcanvas", teleportcanvas },
	{ "movecanvas", movecanvas },
	{ "movewinbykeys", movewinbykeys },
	{ "resizewinbykeys", resizewinbykeys },
	{ "movecanvasmouse", movecanvasmouse },
	{ "centerwindow", centerwindow },
	{ "zoomreset", zoomreset },
	{ "zoomoverview", zoomoverview },
	{ "zoom", zoom },
	{ "chvt", chvt },
	{ "moveresize", moveresize },
	{ "spawnregion", spawnregion },
	{ "reloadconfig", reloadconfig },
	{ "menu", menuopen },
	{ "run", shellcmd },
};

/* function implementations */
void
applybounds(Client *c, struct wlr_box *bbox)
{
	/* set minimum possible */
	c->geom.width = MAX(1 + 2 * (int)c->bw, c->geom.width);
	c->geom.height = MAX(1 + 2 * (int)c->bw + (int)c->th, c->geom.height);

	if (c->geom.x >= bbox->x + bbox->width)
		c->geom.x = bbox->x + bbox->width - c->geom.width;
	if (c->geom.y >= bbox->y + bbox->height)
		c->geom.y = bbox->y + bbox->height - c->geom.height;
	if (c->geom.x + c->geom.width <= bbox->x)
		c->geom.x = bbox->x;
	if (c->geom.y + c->geom.height <= bbox->y)
		c->geom.y = bbox->y;
}

void
applyrules(Client *c)
{
	/* rule matching */
	const char *appid, *title;
	uint32_t newtags = 0;
	size_t ri;
	int i;
	Monitor *mon = selmon, *m;

	appid = client_get_appid(c);
	title = client_get_title(c);

	for (ri = 0; ri < config.nrules; ri++) {
		const Rule *r = &rules[ri];
		if ((!r->title || strstr(title, r->title))
				&& (!r->id || strstr(appid, r->id))) {
			newtags |= r->tags;
			i = 0;
			wl_list_for_each(m, &mons, link) {
				if (r->monitor == i++)
					mon = m;
			}
		}
	}

	setmon(c, mon, newtags);
}

void
arrange(Monitor *m)
{
	Client *c;

	if (!m->wlr_output->enabled)
		return;

	wl_list_for_each(c, &clients, link) {
		if (c->mon == m) {
			wlr_scene_node_set_enabled(&c->scene->node, VISIBLEON(c, m) && c != waiting_geo_client);
			client_set_suspended(c, !VISIBLEON(c, m));
		}
	}

	wlr_scene_node_set_enabled(&m->fullscreen_bg->node,
			(c = focustop(m)) && c->isfullscreen);

	/* zoom */
	zoom_apply(m);
	/* zoom end */
	motionnotify(0, NULL, 0, 0, 0, 0);
	checkidleinhibitor(NULL);
}

void
arrangelayer(Monitor *m, struct wl_list *list, struct wlr_box *usable_area, int exclusive)
{
	LayerSurface *l;
	struct wlr_box full_area = m->m;

	wl_list_for_each(l, list, link) {
		struct wlr_layer_surface_v1 *layer_surface = l->layer_surface;

		if (!layer_surface->initialized)
			continue;

		if (exclusive != (layer_surface->current.exclusive_zone > 0))
			continue;

		wlr_scene_layer_surface_v1_configure(l->scene_layer, &full_area, usable_area);
		wlr_scene_node_set_position(&l->popups->node, l->scene->node.x, l->scene->node.y);
	}
}

void
arrangelayers(Monitor *m)
{
	int i;
	struct wlr_box usable_area = m->m;
	LayerSurface *l;
	uint32_t layers_above_shell[] = {
		ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
		ZWLR_LAYER_SHELL_V1_LAYER_TOP,
	};
	if (!m->wlr_output->enabled)
		return;

	/* Arrange exclusive surfaces from top->bottom */
	for (i = 3; i >= 0; i--)
		arrangelayer(m, &m->layers[i], &usable_area, 1);

	if (!wlr_box_equal(&usable_area, &m->w)) {
		m->w = usable_area;
		arrange(m);
	}

	/* Arrange non-exclusive surfaces from top->bottom */
	for (i = 3; i >= 0; i--)
		arrangelayer(m, &m->layers[i], &usable_area, 0);

	/* Find topmost keyboard interactive layer, if such a layer exists */
	for (i = 0; i < (int)LENGTH(layers_above_shell); i++) {
		wl_list_for_each_reverse(l, &m->layers[layers_above_shell[i]], link) {
			if (locked || !l->layer_surface->current.keyboard_interactive || !l->mapped)
				continue;
			/* Deactivate the focused client. */
			focusclient(NULL, 0);
			exclusive_focus = l;
			client_notify_enter(l->layer_surface->surface, wlr_seat_get_keyboard(seat));
			return;
		}
	}
}

void
axisnotify(struct wl_listener *listener, void *data)
{
  /* click */
  unsigned int click;
  Client *c;
  LayerSurface *l;
  /* click end */
	struct wlr_pointer_axis_event *event = data;
	struct wlr_keyboard *keyboard;
	uint32_t mods;
	const Button *b;
	size_t bi;

	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);

	/* pop-up menu: the wheel scrolls its panels, clients do not see it */
	if (menu_is_open()) {
		if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL)
			menu_axis(event->delta);
		return;
	}
  
  /* click */
  click = ClkRoot;
	xytonode(cursor->x, cursor->y, NULL, &c, &l, NULL, NULL);
	if (c)
		click = ClkClient;
	else if (l)
		click = layer_is_wallpaper(l) ? ClkRoot : ClkLayerShell;
  /* click end */

	keyboard = wlr_seat_get_keyboard(seat);
	mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;

	if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		/* zoom */
		unsigned int btn = (event->delta > 0 || event->delta_discrete > 0)
				? SCROLL_DOWN : SCROLL_UP;
		for (bi = 0; bi < config.nbuttons; bi++) {
			b = &buttons[bi];
			if (CLEANMASK(mods) == CLEANMASK(b->mod)
          //                  /       click       /
					&& btn == b->button && click == b->click && b->func) {
				b->func(&b->arg);
				return;
			}
		}
		/* zoom end */
	}

	wlr_seat_pointer_notify_axis(seat,
			event->time_msec, event->orientation, event->delta,
			event->delta_discrete, event->source, event->relative_direction);
}

void
buttonpress(struct wl_listener *listener, void *data)
{
  /* click */
	unsigned int click;
  /* click end */
	struct wlr_pointer_button_event *event = data;
	struct wlr_keyboard *keyboard;
	uint32_t mods;
	Client *c;
	LayerSurface *l;
	const Button *b;
	size_t bi;

	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);

	/* pop-up menu: it gets every click, including the release of the button
	 * that opened it (that release activates the hovered row), clients see none */
	if (menu_is_open()) {
		menu_button(event->button,
				event->state == WL_POINTER_BUTTON_STATE_PRESSED);
		return;
	}
	if (killpick) {
		killpick_button(event->button,
				event->state == WL_POINTER_BUTTON_STATE_PRESSED);
		return;
	}

	focus_hold = NULL; /* a click decides the focus from now on */

  /* click */
  click = ClkRoot;
	xytonode(cursor->x, cursor->y, NULL, &c, &l, NULL, NULL);
	if (c)
		click = ClkClient;
	else if (l)
		click = layer_is_wallpaper(l) ? ClkRoot : ClkLayerShell;
	wlr_log(WLR_DEBUG, "buttonpress: c=%p l=%p click=%u (0=Client,1=LayerShell,2=Root)", (void*)c, (void*)l, click);
  /* click end */

	switch (event->state) {
	case WL_POINTER_BUTTON_STATE_PRESSED:
		cursor_mode = CurPressed;
		selmon = xytomon(cursor->x, cursor->y);
		if (locked)
			break;

		/* spawnregion */
		if (spawnregion_active && event->button == BTN_LEFT) {
			spawnregion_x1 = cursor->x;
			spawnregion_y1 = cursor->y;
			spawnregion_x2 = cursor->x;
			spawnregion_y2 = cursor->y;
			if (SPAWNREGION_STYLE == 2) {
				int i;
				for (i = 0; i < 4; i++) {
					if (!spawnregion_border[i]) {
						const float *oc = spawnregion_outer_border_color;
						spawnregion_border[i] = wlr_scene_rect_create(layers[LyrBlock],
							1, 1, (float[4]){oc[0], oc[1], oc[2], oc[3]});
					}
				}
				for (i = 4; i < 8; i++) {
					if (!spawnregion_border[i]) {
						const float *ic = spawnregion_inner_border_color;
						spawnregion_border[i] = wlr_scene_rect_create(layers[LyrBlock],
							1, 1, (float[4]){ic[0], ic[1], ic[2], ic[3]});
					}
				}
			} else {
				if (!spawnregion_rect) {
					if (SPAWNREGION_STYLE == 1)
						spawnregion_rect = wlr_scene_rect_create(layers[LyrBlock],
							1, 1, SPAWNREGION_COLOR);
					else
						spawnregion_rect = wlr_scene_rect_create(layers[LyrBlock],
							1, 1, (float[4]){0.2f, 0.5f, 1.0f, 0.0f});
				}
				wlr_scene_node_set_position(&spawnregion_rect->node,
					(int)spawnregion_x1, (int)spawnregion_y1);
				wlr_scene_rect_set_size(spawnregion_rect, 1, 1);
				wlr_scene_node_set_enabled(&spawnregion_rect->node, 1);
			}
			cursor_mode = CurSpawnRegion;
			return;
		}
		/* spawnregion_end */

		/* Change focus if the button was _pressed_ over a client */
		xytonode(cursor->x, cursor->y, NULL, &c, NULL, NULL, NULL);
		// if (c && (!client_is_unmanaged(c) || client_wants_focus(c))) // not click
    if (click == ClkClient && (!client_is_unmanaged(c) || client_wants_focus(c))) // click
			focusclient(c, 1);

		keyboard = wlr_seat_get_keyboard(seat);
		mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
		for (bi = 0; bi < config.nbuttons; bi++) {
			b = &buttons[bi];
			if (CLEANMASK(mods) == CLEANMASK(b->mod) &&
          //                         /     click        /
					event->button == b->button && click == b->click && b->func) {
				b->func(&b->arg);
				/* A mouse-bound menu stays open while that button is down;
				 * its release picks the row the pointer ends up over. */
				if (menu_is_open())
					menu_set_hold(event->button);
				return;
			}
		}
		if (!CLEANMASK(mods) && event->button == BTN_LEFT && c
				&& !seat->drag && !active_constraint
				&& !seat->pointer_state.button_count
				&& !wlr_seat_pointer_has_grab(seat)
				&& titlebar_tab_hit(c, cursor->x, cursor->y)) {
			moveresize(&(Arg){.ui = CurMove});
			return;
		}
		break;
	case WL_POINTER_BUTTON_STATE_RELEASED:
		/* If you released any buttons, we exit interactive move/resize mode. */
		/* TODO: should reset to the pointer focus's current setcursor */
		if (!locked && cursor_mode != CurNormal && cursor_mode != CurPressed) {
			int was_move = (cursor_mode == CurMove) && !canvas_panning;
			double fvx = 0.0, fvy = 0.0;
			/* infinite_canvas */
			if (canvas_panning) {
				canvas_panning = 0;
				wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
				cursor_mode = CurNormal;
				/* animation: throw the canvas */
				if (config.inertiacanvas && selmon && vtrack_velocity(&fvx, &fvy))
					fling_start(selmon, fvx, fvy);
				/* animation end */
				return;
			}
			/* infinite_canvas_end */
			/* spawnregion */
			if (cursor_mode == CurSpawnRegion) {
				spawnregion_finish();
				return;
			}
			/* spawnregion_end */
			wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
			cursor_mode = CurNormal;
			/* infinite_canvas: a manual move/resize just finished
			 * under whatever pan is currently active -- that's now
			 * this window's natural framing for future teleports. */
			if (grabc && grabc->mon) {
				int tagidx = getcurrenttag(grabc->mon);
				grabc->home_cx = grabc->mon->canvas[tagidx].cx;
				grabc->home_cy = grabc->mon->canvas[tagidx].cy;
			}
			/* infinite_canvas_end */
			/* animation: throw the window */
			if (was_move && config.inertia && grabc && grabc->mon
					&& !grabc->isfullscreen && vtrack_velocity(&fvx, &fvy)) {
				grabc->dragging = 0; /* the glide continues from where it is */
				glide_start(grabc, fvx, fvy);
			}
			/* animation end */
			/* Drop the window off on its new monitor */
			selmon = xytomon(cursor->x, cursor->y);
			setmon(grabc, selmon, 0);
			grabc = NULL;
			return;
		}
		cursor_mode = CurNormal;
		break;
	}
	/* If the event wasn't handled by the compositor, notify the client with
	 * pointer focus that a button press has occurred */
	wlr_seat_pointer_notify_button(seat,
			event->time_msec, event->button, event->state);
}

void
chvt(const Arg *arg)
{
	wlr_session_change_vt(session, arg->ui);
}

void
checkidleinhibitor(struct wlr_surface *exclude)
{
	int inhibited = 0, unused_lx, unused_ly;
	struct wlr_idle_inhibitor_v1 *inhibitor;
	wl_list_for_each(inhibitor, &idle_inhibit_mgr->inhibitors, link) {
		struct wlr_surface *surface = wlr_surface_get_root_surface(inhibitor->surface);
		struct wlr_scene_tree *tree = surface->data;
		if (exclude != surface && (bypass_surface_visibility || (!tree
				|| wlr_scene_node_coords(&tree->node, &unused_lx, &unused_ly)))) {
			inhibited = 1;
			break;
		}
	}

	wlr_idle_notifier_v1_set_inhibited(idle_notifier, inhibited);
}

void
cleanup(void)
{
	config_watch_stop();
	menu_finish();
	if (titlebar_timer) {
		wl_event_source_remove(titlebar_timer);
		titlebar_timer = NULL;
	}
	titlebar_font_unload();
	cleanuplisteners();
#ifdef XWAYLAND
	wlr_xwayland_destroy(xwayland);
	xwayland = NULL;
#endif
	wl_display_destroy_clients(dpy);
	if (child_pid > 0) {
		kill(-child_pid, SIGTERM);
		waitpid(child_pid, NULL, 0);
	}
	wlr_xcursor_manager_destroy(cursor_mgr);

	destroykeyboardgroup(&kb_group->destroy, NULL);

	/* If it's not destroyed manually, it will cause a use-after-free of wlr_seat.
	 * Destroy it until it's fixed on the wlroots side */
	wlr_backend_destroy(backend);

	wl_display_destroy(dpy);
	/* Destroy after the wayland display (when the monitors are already destroyed)
	   to avoid destroying them with an invalid scene output. */
	wlr_scene_node_destroy(&scene->tree.node);
}

void
cleanupmon(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, destroy);
	LayerSurface *l, *tmp;
	size_t i;

	/* m->layers[i] are intentionally not unlinked */
	for (i = 0; i < LENGTH(m->layers); i++) {
		wl_list_for_each_safe(l, tmp, &m->layers[i], link)
			wlr_layer_surface_v1_destroy(l->layer_surface);
	}

	ghosts_drop(m); /* animation */
	wl_list_remove(&m->destroy.link);
	wl_list_remove(&m->frame.link);
	wl_list_remove(&m->link);
	wl_list_remove(&m->request_state.link);
	if (m->lock_surface)
		destroylocksurface(&m->destroy_lock_surface, NULL);
	m->wlr_output->data = NULL;
	wlr_output_layout_remove(output_layout, m->wlr_output);
	wlr_scene_output_destroy(m->scene_output);

	closemon(m);
	wlr_scene_node_destroy(&m->fullscreen_bg->node);
	/* infinite_canvas */
	{
		MonitorState *ms, *tmp_ms;
		wl_list_for_each_safe(ms, tmp_ms, &savedstates, link) {
			if (strcmp(ms->name, m->wlr_output->name) == 0) {
				wl_list_remove(&ms->link);
				free(ms->canvas);
				free(ms);
				break;
			}
		}
		ms = ecalloc(1, sizeof(MonitorState));
		strncpy(ms->name, m->wlr_output->name, sizeof(ms->name) - 1);
		ms->seltags = m->seltags;
		ms->tagset[0] = m->tagset[0];
		ms->tagset[1] = m->tagset[1];
		ms->canvas = m->canvas;
		m->canvas = NULL;
		ms->zoom_scale = m->zoom_scale;
		ms->zoom_target = m->zoom_target;
		ms->zoom_pan_x = m->zoom_pan_x;
		ms->zoom_pan_y = m->zoom_pan_y;
		wl_list_insert(&savedstates, &ms->link);
	}
	/* infinite_canvas_end */
	free(m);
}

void
cleanuplisteners(void)
{
	wl_list_remove(&cursor_axis.link);
	wl_list_remove(&cursor_button.link);
	wl_list_remove(&cursor_frame.link);
	wl_list_remove(&cursor_motion.link);
	wl_list_remove(&cursor_motion_absolute.link);
	wl_list_remove(&cursor_swipe_begin.link);
	wl_list_remove(&cursor_swipe_update.link);
	wl_list_remove(&cursor_swipe_end.link);
	wl_list_remove(&cursor_pinch_begin.link);
	wl_list_remove(&cursor_pinch_update.link);
	wl_list_remove(&cursor_pinch_end.link);
	wl_list_remove(&gpu_reset.link);
	wl_list_remove(&new_idle_inhibitor.link);
	wl_list_remove(&layout_change.link);
	wl_list_remove(&new_input_device.link);
	wl_list_remove(&new_virtual_keyboard.link);
	wl_list_remove(&new_virtual_pointer.link);
	wl_list_remove(&new_pointer_constraint.link);
	wl_list_remove(&new_output.link);
	wl_list_remove(&new_xdg_toplevel.link);
	wl_list_remove(&new_xdg_decoration.link);
	wl_list_remove(&new_xdg_popup.link);
	wl_list_remove(&new_layer_surface.link);
	wl_list_remove(&output_mgr_apply.link);
	wl_list_remove(&output_mgr_test.link);
	wl_list_remove(&output_power_mgr_set_mode.link);
	wl_list_remove(&request_activate.link);
	wl_list_remove(&request_cursor.link);
	wl_list_remove(&request_set_psel.link);
	wl_list_remove(&request_set_sel.link);
	wl_list_remove(&request_set_cursor_shape.link);
	wl_list_remove(&request_start_drag.link);
	wl_list_remove(&start_drag.link);
	wl_list_remove(&new_session_lock.link);
#ifdef XWAYLAND
	wl_list_remove(&new_xwayland_surface.link);
	wl_list_remove(&xwayland_ready.link);
#endif
}

void
closemon(Monitor *m)
{
	/* update selmon if needed and
	 * move closed monitor's clients to the focused one */
	Client *c;
	int i = 0, nmons = wl_list_length(&mons);
	if (!nmons) {
		selmon = NULL;
	} else if (m == selmon) {
		do /* don't switch to disabled mons */
			selmon = wl_container_of(mons.next, selmon, link);
		while (!selmon->wlr_output->enabled && i++ < nmons);

		if (!selmon->wlr_output->enabled)
			selmon = NULL;
	}

	wl_list_for_each(c, &clients, link) {
		if (c->geom.x > m->m.width)
			resize(c, (struct wlr_box){.x = c->geom.x - m->w.width, .y = c->geom.y,
					.width = c->geom.width, .height = c->geom.height}, 0);
		if (c->mon == m)
			setmon(c, selmon, c->tags);
	}
	focusclient(focustop(selmon), 1);
	printstatus();
}

void
commitlayersurfacenotify(struct wl_listener *listener, void *data)
{
	LayerSurface *l = wl_container_of(listener, l, surface_commit);
	struct wlr_layer_surface_v1 *layer_surface = l->layer_surface;
	struct wlr_scene_tree *scene_layer = layers[layermap[layer_surface->current.layer]];
	struct wlr_layer_surface_v1_state old_state;

	if (l->layer_surface->initial_commit) {
		client_set_scale(layer_surface->surface, l->mon->wlr_output->scale);

		/* Temporarily set the layer's current state to pending
		 * so that we can easily arrange it */
		old_state = l->layer_surface->current;
		l->layer_surface->current = l->layer_surface->pending;
		arrangelayers(l->mon);
		l->layer_surface->current = old_state;
		return;
	}

	if (layer_surface->current.committed == 0 && l->mapped == layer_surface->surface->mapped)
		return;
	l->mapped = layer_surface->surface->mapped;

	if (scene_layer != l->scene->node.parent) {
		wlr_scene_node_reparent(&l->scene->node, scene_layer);
		wl_list_remove(&l->link);
		wl_list_insert(&l->mon->layers[layer_surface->current.layer], &l->link);
		wlr_scene_node_reparent(&l->popups->node, (layer_surface->current.layer
				< ZWLR_LAYER_SHELL_V1_LAYER_TOP ? layers[LyrTop] : scene_layer));
	}

	arrangelayers(l->mon);
}

void
commitnotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, commit);

	if (c->surface.xdg->initial_commit) {
		/*
		 * Get the monitor this client will be rendered on
		 * Note that if the user set a rule in which the client is placed on
		 * a different monitor based on its title, this will likely select
		 * a wrong monitor.
		 */
		applyrules(c);
		if (c->mon) {
			client_set_scale(client_surface(c), c->mon->wlr_output->scale);
		}
		setmon(c, NULL, 0); /* Make sure to reapply rules in mapnotify() */

		wlr_xdg_toplevel_set_wm_capabilities(c->surface.xdg->toplevel,
				WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN);
		if (c->decoration)
			requestdecorationmode(&c->set_decoration_mode, c->decoration);
		wlr_xdg_toplevel_set_size(c->surface.xdg->toplevel, 0, 0);
		return;
	}

	resize(c, c->geom, !c->isfullscreen);

	/* mark a pending resize as completed */
	if (c->resize && c->resize <= c->surface.xdg->current.configure_serial)
		c->resize = 0;

	/* zoom */
	if (c->mon && fabs(c->mon->zoom_scale - 1.0) >= 1e-9)
		wlr_scene_node_for_each_buffer(&c->scene->node, zoom_scale_buffers, c);
	/* zoom end */

	/* animation: remember the newest buffer; the surface has none left by
	 * the time unmapnotify() runs, and the close animation needs a picture */
	if (config.animateclose && c->surface.xdg->surface->buffer) {
		struct wlr_buffer *nb = &c->surface.xdg->surface->buffer->base;
		if (nb != c->last_buf) {
			wlr_buffer_lock(nb);
			if (c->last_buf)
				wlr_buffer_unlock(c->last_buf);
			c->last_buf = nb;
		}
	}
	/* animation end */
}

void
commitpopup(struct wl_listener *listener, void *data)
{
	struct wlr_surface *surface = data;
	struct wlr_xdg_popup *popup = wlr_xdg_popup_try_from_wlr_surface(surface);
	LayerSurface *l = NULL;
	Client *c = NULL;
	struct wlr_box box;
	int type = -1;

	if (!popup->base->initial_commit)
		return;

	type = toplevel_from_wlr_surface(popup->base->surface, &c, &l);
	if (!popup->parent || type < 0)
		return;
	popup->base->surface->data = wlr_scene_xdg_surface_create(
			popup->parent->data, popup->base);
	if ((l && !l->mon) || (c && !c->mon)) {
		wlr_xdg_popup_destroy(popup);
		return;
	}
	box = type == LayerShell ? l->mon->m : c->mon->w;
	box.x -= (type == LayerShell ? l->scene->node.x : c->geom.x);
	box.y -= (type == LayerShell ? l->scene->node.y : c->geom.y);
	/* zoom */
	if (type != LayerShell && c->mon && fabs(c->mon->zoom_scale - 1.0) >= 1e-9) {
		Monitor *_m = c->mon;
		double inv_s = 1.0 / _m->zoom_scale;
		box.x      = (int)llround(-_m->zoom_pan_x * inv_s) - c->geom.x;
		box.y      = (int)llround(-_m->zoom_pan_y * inv_s) - c->geom.y;
		box.width  = MAX(1, (int)llround((double)_m->m.width  * inv_s));
		box.height = MAX(1, (int)llround((double)_m->m.height * inv_s));
	}
	/* zoom end */
	wlr_xdg_popup_unconstrain_from_box(popup, &box);
	/* zoom */
	if (c && c->mon) {
		struct wlr_scene_tree *ptree = popup->parent->data;
		struct wlr_scene_node *pnode;
		PopupZoomData *pzd;
		pnode = wl_container_of(ptree->children.prev, pnode, link);
		pzd = ecalloc(1, sizeof(*pzd));
		pzd->client = c;
		pzd->popup  = popup;
		pzd->node   = pnode;
		pzd->commit.notify  = popup_zoom_commit;
		pzd->destroy.notify = popup_zoom_destroy;
		wl_list_insert(&popup_zoom_list, &pzd->link);
		wl_signal_add(&popup->base->surface->events.commit, &pzd->commit);
		wl_signal_add(&popup->base->events.destroy, &pzd->destroy);
		popup_zoom_commit(&pzd->commit, NULL);
	}
	/* zoom end */
	wl_list_remove(&listener->link);
	free(listener);
}

void
createdecoration(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	Client *c = deco->toplevel->base->data;
	c->decoration = deco;

	LISTEN(&deco->events.request_mode, &c->set_decoration_mode, requestdecorationmode);
	LISTEN(&deco->events.destroy, &c->destroy_decoration, destroydecoration);

	requestdecorationmode(&c->set_decoration_mode, deco);
}

void
createidleinhibitor(struct wl_listener *listener, void *data)
{
	struct wlr_idle_inhibitor_v1 *idle_inhibitor = data;
	LISTEN_STATIC(&idle_inhibitor->events.destroy, destroyidleinhibitor);

	checkidleinhibitor(NULL);
}

void
createkeyboard(struct wlr_keyboard *keyboard)
{
	/* Set the keymap to match the group keymap */
	wlr_keyboard_set_keymap(keyboard, kb_group->wlr_group->keyboard.keymap);

	/* Add the new keyboard to the group */
	wlr_keyboard_group_add_keyboard(kb_group->wlr_group, keyboard);
}

KeyboardGroup *
createkeyboardgroup(void)
{
	KeyboardGroup *group = ecalloc(1, sizeof(*group));
	struct xkb_context *context;
	struct xkb_keymap *keymap;

	group->wlr_group = wlr_keyboard_group_create();
	group->wlr_group->data = group;

	/* Prepare an XKB keymap and assign it to the keyboard group. */
	context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!(keymap = xkb_keymap_new_from_names(context, &xkb_rules,
				XKB_KEYMAP_COMPILE_NO_FLAGS)))
		die("failed to compile keymap");

	wlr_keyboard_set_keymap(&group->wlr_group->keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);

	wlr_keyboard_set_repeat_info(&group->wlr_group->keyboard, repeat_rate, repeat_delay);

	/* Set up listeners for keyboard events */
	LISTEN(&group->wlr_group->keyboard.events.key, &group->key, keypress);
	LISTEN(&group->wlr_group->keyboard.events.modifiers, &group->modifiers, keypressmod);

	group->key_repeat_source = wl_event_loop_add_timer(event_loop, keyrepeat, group);

	/* A seat can only have one keyboard, but this is a limitation of the
	 * Wayland protocol - not wlroots. We assign all connected keyboards to the
	 * same wlr_keyboard_group, which provides a single wlr_keyboard interface for
	 * all of them. Set this combined wlr_keyboard as the seat keyboard.
	 */
	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	return group;
}

void
createlayersurface(struct wl_listener *listener, void *data)
{
	struct wlr_layer_surface_v1 *layer_surface = data;
	LayerSurface *l;
	struct wlr_surface *surface = layer_surface->surface;
	struct wlr_scene_tree *scene_layer = layers[layermap[layer_surface->pending.layer]];

	if (!layer_surface->output
			&& !(layer_surface->output = selmon ? selmon->wlr_output : NULL)) {
		wlr_layer_surface_v1_destroy(layer_surface);
		return;
	}

	l = layer_surface->data = ecalloc(1, sizeof(*l));
	l->type = LayerShell;
	LISTEN(&surface->events.commit, &l->surface_commit, commitlayersurfacenotify);
	LISTEN(&surface->events.unmap, &l->unmap, unmaplayersurfacenotify);
	LISTEN(&layer_surface->events.destroy, &l->destroy, destroylayersurfacenotify);

	l->layer_surface = layer_surface;
	l->mon = layer_surface->output->data;
	l->scene_layer = wlr_scene_layer_surface_v1_create(scene_layer, layer_surface);
	l->scene = l->scene_layer->tree;
	l->popups = surface->data = wlr_scene_tree_create(layer_surface->current.layer
			< ZWLR_LAYER_SHELL_V1_LAYER_TOP ? layers[LyrTop] : scene_layer);
	l->scene->node.data = l->popups->node.data = l;

	wl_list_insert(&l->mon->layers[layer_surface->pending.layer],&l->link);
	wlr_surface_send_enter(surface, layer_surface->output);
}

void
createlocksurface(struct wl_listener *listener, void *data)
{
	SessionLock *lock = wl_container_of(listener, lock, new_surface);
	struct wlr_session_lock_surface_v1 *lock_surface = data;
	Monitor *m = lock_surface->output->data;
	struct wlr_scene_tree *scene_tree = lock_surface->surface->data
			= wlr_scene_subsurface_tree_create(lock->scene, lock_surface->surface);
	m->lock_surface = lock_surface;

	wlr_scene_node_set_position(&scene_tree->node, m->m.x, m->m.y);
	wlr_session_lock_surface_v1_configure(lock_surface, m->m.width, m->m.height);

	LISTEN(&lock_surface->events.destroy, &m->destroy_lock_surface, destroylocksurface);

	if (m == selmon)
		client_notify_enter(lock_surface->surface, wlr_seat_get_keyboard(seat));
}

void
createmon(struct wl_listener *listener, void *data)
{
	/* This event is raised by the backend when a new output (aka a display or
	 * monitor) becomes available. */
	struct wlr_output *wlr_output = data;
  struct wlr_output_mode *mode = wl_container_of(wlr_output->modes.next, mode, link);
	const MonitorRule *r;
	size_t i, mi;
	struct wlr_output_state state;
	Monitor *m;

	if (!wlr_output_init_render(wlr_output, alloc, drw))
		return;

	m = wlr_output->data = ecalloc(1, sizeof(*m));
	m->wlr_output = wlr_output;

	for (i = 0; i < LENGTH(m->layers); i++)
		wl_list_init(&m->layers[i]);
 
	wlr_output_state_init(&state);
	/* Initialize monitor state using configured rules */
	m->tagset[0] = m->tagset[1] = 1;
	for (mi = 0; mi < config.nmonrules; mi++) {
		r = &monrules[mi];
		if (!r->name || strstr(wlr_output->name, r->name)) {
			m->m.x = r->x;
			m->m.y = r->y;
			wlr_output_state_set_scale(&state, r->scale);
			wlr_output_state_set_transform(&state, r->rr);

			wlr_output_state_set_adaptive_sync_enabled(&state, r->adaptive);

			if(r->mode == -1)
				wlr_output_state_set_custom_mode(&state, r->resx, r->resy,
				(int) (r->rate > 0 ? r->rate * 1000 : 0));
			else if (!wl_list_empty(&wlr_output->modes)) {
				for (int j = 0; j < r->mode; j++) {
					mode = wl_container_of(mode->link.next, mode, link);
				}
				wlr_output_state_set_mode(&state, mode);
			}

			break;
		}
	}

	/* infinite_canvas */
	{
		int restored = 0;
		MonitorState *ms = NULL, *iter;
		unsigned int _i;
		wl_list_for_each(iter, &savedstates, link) {
			if (strcmp(iter->name, wlr_output->name) == 0) {
				ms = iter;
				break;
			}
		}
		if (ms) {
			m->seltags = ms->seltags;
			m->tagset[0] = ms->tagset[0];
			m->tagset[1] = ms->tagset[1];
			m->canvas = ms->canvas;
			ms->canvas = NULL;
			m->zoom_scale = ms->zoom_scale;
			m->zoom_target = ms->zoom_target;
			m->zoom_pan_x = ms->zoom_pan_x;
			m->zoom_pan_y = ms->zoom_pan_y;
			wl_list_remove(&ms->link);
			free(ms);
			restored = 1;
		} else {
			m->canvas = ecalloc(MAX_TAGS, sizeof(CanvasOffset));
			for (_i = 0; _i < MAX_TAGS; _i++) {
				m->canvas[_i].cx = 0;
				m->canvas[_i].cy = 0;
			}
		}
		if (!restored) {
			m->zoom_scale = 1.0;
			m->zoom_target = 1.0;
			m->zoom_pan_x = 0.0;
			m->zoom_pan_y = 0.0;
		}
		m->zoom_anim_t = 1.0;
		m->zoom_start_scale = 1.0;
		m->zoom_start_pan_x = 0.0;
		m->zoom_start_pan_y = 0.0;
		m->zoom_popups_dirty = 0;
	}
	/* infinite_canvas_end */
	wlr_output_state_set_mode(&state, wlr_output_preferred_mode(wlr_output));

	/* Set up event listeners */
	LISTEN(&wlr_output->events.frame, &m->frame, rendermon);
	LISTEN(&wlr_output->events.destroy, &m->destroy, cleanupmon);
	LISTEN(&wlr_output->events.request_state, &m->request_state, requestmonstate);

	wlr_output_state_set_enabled(&state, 1);
	wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);

	wl_list_insert(&mons, &m->link);
	printstatus();

	/* The xdg-protocol specifies:
	 *
	 * If the fullscreened surface is not opaque, the compositor must make
	 * sure that other screen content not part of the same surface tree (made
	 * up of subsurfaces, popups or similarly coupled surfaces) are not
	 * visible below the fullscreened surface.
	 *
	 */
	/* updatemons() will resize and set correct position */
	m->fullscreen_bg = wlr_scene_rect_create(layers[LyrFS], 0, 0,
			config.fullscreen_bg);
	wlr_scene_node_set_enabled(&m->fullscreen_bg->node, 0);

	/* Adds this to the output layout in the order it was configured.
	 *
	 * The output layout utility automatically adds a wl_output global to the
	 * display, which Wayland clients can see to find out information about the
	 * output (such as DPI, scale factor, manufacturer, etc).
	 */
	m->scene_output = wlr_scene_output_create(scene, wlr_output);
	if (m->m.x == -1 && m->m.y == -1)
		wlr_output_layout_add_auto(output_layout, wlr_output);
	else
		wlr_output_layout_add(output_layout, wlr_output, m->m.x, m->m.y);
}

void
createnotify(struct wl_listener *listener, void *data)
{
	/* This event is raised when a client creates a new toplevel (application window). */
	struct wlr_xdg_toplevel *toplevel = data;
	Client *c = NULL;

	/* Allocate a Client for this surface */
	c = toplevel->base->data = ecalloc(1, sizeof(*c));
	c->surface.xdg = toplevel->base;

	client_apply_decoration(c, 1);

	LISTEN(&toplevel->base->surface->events.commit, &c->commit, commitnotify);
	LISTEN(&toplevel->base->surface->events.map, &c->map, mapnotify);
	LISTEN(&toplevel->base->surface->events.unmap, &c->unmap, unmapnotify);
	LISTEN(&toplevel->events.destroy, &c->destroy, destroynotify);
	LISTEN(&toplevel->events.request_fullscreen, &c->fullscreen, fullscreennotify);
	LISTEN(&toplevel->events.request_maximize, &c->maximize, maximizenotify);
	LISTEN(&toplevel->events.set_title, &c->set_title, updatetitle);
}

void
createpointer(struct wlr_pointer *pointer)
{
	wlr_cursor_attach_input_device(cursor, &pointer->base);
}

void
createpointerconstraint(struct wl_listener *listener, void *data)
{
	PointerConstraint *pointer_constraint = ecalloc(1, sizeof(*pointer_constraint));
	pointer_constraint->constraint = data;
	LISTEN(&pointer_constraint->constraint->events.destroy,
			&pointer_constraint->destroy, destroypointerconstraint);
}

void
createpopup(struct wl_listener *listener, void *data)
{
	/* This event is raised when a client (either xdg-shell or layer-shell)
	 * creates a new popup. */
	struct wlr_xdg_popup *popup = data;
	LISTEN_STATIC(&popup->base->surface->events.commit, commitpopup);
}

void
cursorconstrain(struct wlr_pointer_constraint_v1 *constraint)
{
	if (active_constraint == constraint)
		return;

	if (active_constraint)
		wlr_pointer_constraint_v1_send_deactivated(active_constraint);

	active_constraint = constraint;
	wlr_pointer_constraint_v1_send_activated(constraint);
}

void
cursorframe(struct wl_listener *listener, void *data)
{
	/* This event is forwarded by the cursor when a pointer emits a frame
	 * event. Frame events are sent after regular pointer events to group
	 * multiple events together. For instance, two axis events may happen at the
	 * same time, in which case a frame event won't be sent in between. */
	/* Notify the client with pointer focus of the frame event. */
	wlr_seat_pointer_notify_frame(seat);
}

static Monitor *
gesture_monitor(void)
{
	Monitor *m = xytomon(cursor->x, cursor->y);
	return m ? m : selmon;
}

void
swipe_begin(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_begin_event *event = data;

	wlr_pointer_gestures_v1_send_swipe_begin(pointer_gestures, seat,
			event->time_msec, event->fingers);
	if (event->fingers != 3)
		return;
	if (locked || menu_is_open() || killpick || spawnregion_active)
		return;
	if (cursor_mode == CurMove || cursor_mode == CurResize || canvas_panning)
		return;

	gesture_swipe_fingers = event->fingers;
	anim_cancel(gesture_monitor());
	/* prevent the focused client from getting confused by a gesture takeover */
	wlr_seat_pointer_notify_clear_focus(seat);
	canvas_panning = 1;
	vtrack_reset();
	canvas_pan_cum_x = 0.0;
	canvas_pan_cum_y = 0.0;
	canvas_pan_last_x = cursor->x;
	canvas_pan_last_y = cursor->y;
	canvas_pan_accum_x = 0.0f;
	canvas_pan_accum_y = 0.0f;
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "grab");
	cursor_mode = CurMove;
}

void
swipe_update(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_update_event *event = data;
	Monitor *m;
	double pdx_f, pdy_f;
	int pdx, pdy, tagidx;
	Client *pc;

	wlr_pointer_gestures_v1_send_swipe_update(pointer_gestures, seat,
			event->time_msec, event->dx, event->dy);
	if (gesture_swipe_fingers != 3 || !canvas_panning)
		return;
	m = gesture_monitor();
	if (!m)
		return;
	tagidx = getcurrenttag(m);
	if (movecanvasmouse_multiplier_is_affected_by_zoom) {
		double s = fabs(m->zoom_scale) < 1e-9 ? 1.0 : m->zoom_scale;
		pdx_f = event->dx * canvas_pan_multiplier / s;
		pdy_f = event->dy * canvas_pan_multiplier / s;
	} else {
		pdx_f = event->dx * canvas_pan_multiplier;
		pdy_f = event->dy * canvas_pan_multiplier;
	}
	canvas_pan_accum_x += (float)pdx_f;
	canvas_pan_accum_y += (float)pdy_f;
	pdx = (int)canvas_pan_accum_x;
	pdy = (int)canvas_pan_accum_y;
	canvas_pan_accum_x -= pdx;
	canvas_pan_accum_y -= pdy;
	if (pdx == 0 && pdy == 0)
		return;
	if (config.canvassmooth > 0.0 && m->wlr_output->enabled) {
		if (m->cdrag_x == 0.0 && m->cdrag_y == 0.0) {
			m->cdrag_rx = m->cdrag_ry = 0.0;
			m->cdrag_last_ms = eve_monotonic_ms();
		}
		m->cdrag_tag = tagidx;
		m->cdrag_x += pdx;
		m->cdrag_y += pdy;
		wlr_output_schedule_frame(m->wlr_output);
	} else {
		m->canvas[tagidx].cx += pdx;
		m->canvas[tagidx].cy += pdy;
		wl_list_for_each(pc, &clients, link) {
			if (!VISIBLEON(pc, m))
				continue;
			pc->geom.x += pdx;
			pc->geom.y += pdy;
		}
		zoom_apply(m);
	}
	canvas_pan_cum_x += pdx;
	canvas_pan_cum_y += pdy;
	vtrack_add(canvas_pan_cum_x, canvas_pan_cum_y);
}

void
swipe_end(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_end_event *event = data;
	Monitor *m;
	double fvx = 0.0, fvy = 0.0;

	wlr_pointer_gestures_v1_send_swipe_end(pointer_gestures, seat,
			event->time_msec, event->cancelled);
	if (gesture_swipe_fingers != 3)
		return;
	gesture_swipe_fingers = 0;
	if (!canvas_panning)
		return;
	canvas_panning = 0;
	cursor_mode = CurNormal;
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	m = gesture_monitor();
	if (!event->cancelled && config.inertiacanvas && m && vtrack_velocity(&fvx, &fvy))
		fling_start(m, fvx, fvy);
}

void
pinch_begin(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_begin_event *event = data;

	wlr_pointer_gestures_v1_send_pinch_begin(pointer_gestures, seat,
			event->time_msec, event->fingers);
	if (event->fingers < 2 || locked || menu_is_open() || killpick || spawnregion_active)
		return;
	if (cursor_mode == CurMove || cursor_mode == CurResize)
		return;
	gesture_pinch_fingers = event->fingers;
	gesture_pinch_last_scale = 1.0;
	anim_cancel(gesture_monitor());
}

void
pinch_update(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_update_event *event = data;
	Monitor *m;
	double ds, old_s, new_s, fx, fy;

	wlr_pointer_gestures_v1_send_pinch_update(pointer_gestures, seat,
			event->time_msec, event->dx, event->dy,
			event->scale, event->rotation);
	m = gesture_monitor();
	if (gesture_pinch_fingers < 2 || !m)
		return;

	old_s = fabs(m->zoom_scale) < 1e-9 ? 1.0 : m->zoom_scale;

	/* Two-finger pan while pinching. */
	if (fabs(event->dx) > 0.01 || fabs(event->dy) > 0.01) {
		m->zoom_pan_x += event->dx;
		m->zoom_pan_y += event->dy;
	}

	ds = event->scale / (gesture_pinch_last_scale > 0.001 ? gesture_pinch_last_scale : 1.0);
	gesture_pinch_last_scale = event->scale;
	if (ds < 0.98 || ds > 1.02) {
		new_s = old_s * ds;
		if (new_s < ZOOMMIN) new_s = ZOOMMIN;
		if (new_s > ZOOMMAX) new_s = ZOOMMAX;
		fx = cursor->x;
		fy = cursor->y;
		m->zoom_anchor_fx = fx;
		m->zoom_anchor_fy = fy;
		m->zoom_anchor_lx = (fx - m->zoom_pan_x) / old_s;
		m->zoom_anchor_ly = (fy - m->zoom_pan_y) / old_s;
		m->zoom_target = new_s;
		m->zoom_scale = new_s;
		m->zoom_pan_x = fx - m->zoom_anchor_lx * new_s;
		m->zoom_pan_y = fy - m->zoom_anchor_ly * new_s;
	}
	m->zoom_anim_t = 1.0;
	m->zoom_popups_dirty = 1;
	zoom_apply(m);
}

void
pinch_end(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_end_event *event = data;

	wlr_pointer_gestures_v1_send_pinch_end(pointer_gestures, seat,
			event->time_msec, event->cancelled);
	gesture_pinch_fingers = 0;
	gesture_pinch_last_scale = 1.0;
}


void
cursorwarptohint(void)
{
	Client *c = NULL;
	double sx = active_constraint->current.cursor_hint.x;
	double sy = active_constraint->current.cursor_hint.y;

	toplevel_from_wlr_surface(active_constraint->surface, &c, NULL);
	if (c && active_constraint->current.cursor_hint.enabled) {
		wlr_cursor_warp(cursor, NULL, sx + c->geom.x + c->bw, sy + c->geom.y + c->bw + c->th);
		wlr_seat_pointer_warp(active_constraint->seat, sx, sy);
	}
}

void
destroydecoration(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, destroy_decoration);

	wl_list_remove(&c->destroy_decoration.link);
	wl_list_remove(&c->set_decoration_mode.link);
}

void
destroydragicon(struct wl_listener *listener, void *data)
{
	/* Focus enter isn't sent during drag, so refocus the focused node. */
	focusclient(focustop(selmon), 1);
	motionnotify(0, NULL, 0, 0, 0, 0);
	wl_list_remove(&listener->link);
	free(listener);
}

void
destroyidleinhibitor(struct wl_listener *listener, void *data)
{
	/* `data` is the wlr_surface of the idle inhibitor being destroyed,
	 * at this point the idle inhibitor is still in the list of the manager */
	checkidleinhibitor(wlr_surface_get_root_surface(data));
	wl_list_remove(&listener->link);
	free(listener);
}

void
destroylayersurfacenotify(struct wl_listener *listener, void *data)
{
	LayerSurface *l = wl_container_of(listener, l, destroy);

	wl_list_remove(&l->link);
	wl_list_remove(&l->destroy.link);
	wl_list_remove(&l->unmap.link);
	wl_list_remove(&l->surface_commit.link);
	wlr_scene_node_destroy(&l->scene->node);
	wlr_scene_node_destroy(&l->popups->node);
	free(l);
}

void
destroylock(SessionLock *lock, int unlock)
{
	wlr_seat_keyboard_notify_clear_focus(seat);
	if ((locked = !unlock))
		goto destroy;

	wlr_scene_node_set_enabled(&locked_bg->node, 0);

	focusclient(focustop(selmon), 0);
	motionnotify(0, NULL, 0, 0, 0, 0);

destroy:
	wl_list_remove(&lock->new_surface.link);
	wl_list_remove(&lock->unlock.link);
	wl_list_remove(&lock->destroy.link);

	wlr_scene_node_destroy(&lock->scene->node);
	cur_lock = NULL;
	free(lock);
}

void
destroylocksurface(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, destroy_lock_surface);
	struct wlr_session_lock_surface_v1 *surface, *lock_surface = m->lock_surface;

	m->lock_surface = NULL;
	wl_list_remove(&m->destroy_lock_surface.link);

	if (lock_surface->surface != seat->keyboard_state.focused_surface)
		return;

	if (locked && cur_lock && !wl_list_empty(&cur_lock->surfaces)) {
		surface = wl_container_of(cur_lock->surfaces.next, surface, link);
		client_notify_enter(surface->surface, wlr_seat_get_keyboard(seat));
	} else if (!locked) {
		focusclient(focustop(selmon), 1);
	} else {
		wlr_seat_keyboard_clear_focus(seat);
	}
}

void
destroynotify(struct wl_listener *listener, void *data)
{
	/* Called when the xdg_toplevel is destroyed. */
	Client *c = wl_container_of(listener, c, destroy);
	if (c->last_buf) /* animation */
		wlr_buffer_unlock(c->last_buf);
	wl_list_remove(&c->destroy.link);
	wl_list_remove(&c->set_title.link);
	wl_list_remove(&c->fullscreen.link);
#ifdef XWAYLAND
	if (c->type != XDGShell) {
		wl_list_remove(&c->activate.link);
		wl_list_remove(&c->associate.link);
		wl_list_remove(&c->configure.link);
		wl_list_remove(&c->dissociate.link);
		wl_list_remove(&c->set_hints.link);
	} else
#endif
	{
		wl_list_remove(&c->commit.link);
		wl_list_remove(&c->map.link);
		wl_list_remove(&c->unmap.link);
		wl_list_remove(&c->maximize.link);
	}
	free(c);
}

void
destroypointerconstraint(struct wl_listener *listener, void *data)
{
	PointerConstraint *pointer_constraint = wl_container_of(listener, pointer_constraint, destroy);

	if (active_constraint == pointer_constraint->constraint) {
		cursorwarptohint();
		active_constraint = NULL;
	}

	wl_list_remove(&pointer_constraint->destroy.link);
	free(pointer_constraint);
}

void
destroysessionlock(struct wl_listener *listener, void *data)
{
	SessionLock *lock = wl_container_of(listener, lock, destroy);
	destroylock(lock, 0);
}

void
destroykeyboardgroup(struct wl_listener *listener, void *data)
{
	KeyboardGroup *group = wl_container_of(listener, group, destroy);
	wl_event_source_remove(group->key_repeat_source);
	wl_list_remove(&group->key.link);
	wl_list_remove(&group->modifiers.link);
	wl_list_remove(&group->destroy.link);
	wlr_keyboard_group_destroy(group->wlr_group);
	free(group);
}

Monitor *
dirtomon(enum wlr_direction dir)
{
	struct wlr_output *next;
	if (!wlr_output_layout_get(output_layout, selmon->wlr_output))
		return selmon;
	if ((next = wlr_output_layout_adjacent_output(output_layout,
			dir, selmon->wlr_output, selmon->m.x, selmon->m.y)))
		return next->data;
	if ((next = wlr_output_layout_farthest_output(output_layout,
			dir ^ (WLR_DIRECTION_LEFT|WLR_DIRECTION_RIGHT),
			selmon->wlr_output, selmon->m.x, selmon->m.y)))
		return next->data;
	return selmon;
}

void
focusclient(Client *c, int lift)
{
	struct wlr_surface *old = seat->keyboard_state.focused_surface;
	int unused_lx, unused_ly, old_client_type;
	Client *old_c = NULL;
	LayerSurface *old_l = NULL;

	if (locked)
		return;
	if (c != focus_hold)
		focus_hold = NULL;

	/* Raise client in stacking order if requested */
	if (c && lift)
		wlr_scene_node_raise_to_top(&c->scene->node);

	if (c && client_surface(c) == old)
		return;

	if ((old_client_type = toplevel_from_wlr_surface(old, &old_c, &old_l)) == XDGShell) {
		struct wlr_xdg_popup *popup, *tmp;
		wl_list_for_each_safe(popup, tmp, &old_c->surface.xdg->popups, link)
			wlr_xdg_popup_destroy(popup);
	}

	/* Put the new client atop the focus stack and select its monitor */
	if (c && !client_is_unmanaged(c)) {
		wl_list_remove(&c->flink);
		wl_list_insert(&fstack, &c->flink);
		selmon = c->mon;
		c->isurgent = 0;

		/* Don't change border color if there is an exclusive focus or we are
		 * handling a drag operation */
		if (!exclusive_focus && !seat->drag)
			client_set_state(c, TitleFocused);
	}

	/* Deactivate old client if focus is changing */
	if (old && (!c || client_surface(c) != old)) {
		/* If an overlay is focused, don't focus or activate the client,
		 * but only update its position in fstack to render its border with focuscolor
		 * and focus it after the overlay is closed. */
		if (old_client_type == LayerShell && wlr_scene_node_coords(
					&old_l->scene->node, &unused_lx, &unused_ly)
				&& old_l->layer_surface->current.layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP) {
			return;
		} else if (old_c && old_c == exclusive_focus && client_wants_focus(old_c)) {
			return;
		/* Don't deactivate old client if the new one wants focus, as this causes issues with winecfg
		 * and probably other clients */
		} else if (old_c && !client_is_unmanaged(old_c) && (!c || !client_wants_focus(c))) {
			client_set_state(old_c, TitleUnfocused);

			client_activate_surface(old, 0);
		}
	}
	printstatus();

	if (!c) {
		/* With no client, all we have left is to clear focus */
		wlr_seat_keyboard_notify_clear_focus(seat);
		return;
	}

	/* Change cursor surface */
	motionnotify(0, NULL, 0, 0, 0, 0);

	/* Have a client, so focus its top-level wlr_surface */
	client_notify_enter(client_surface(c), wlr_seat_get_keyboard(seat));

	/* Activate the new client */
	client_activate_surface(client_surface(c), 1);
}

void
focusmon(const Arg *arg)
{
	int i = 0, nmons = wl_list_length(&mons);
	if (nmons) {
		do /* don't switch to disabled mons */
			selmon = dirtomon(arg->i);
		while (!selmon->wlr_output->enabled && i++ < nmons);
	}
	focusclient(focustop(selmon), 1);
}

void
focusstack(const Arg *arg)
{
	/* Focus the next or previous client on selmon */
	Client *c, *sel = focustop(selmon);
	if (!sel || (sel->isfullscreen && !client_has_children(sel)))
		return;
	if (arg->i > 0) {
		wl_list_for_each(c, &sel->link, link) {
			if (&c->link == &clients)
				continue; /* wrap past the sentinel node */
			if (VISIBLEON(c, selmon))
				break; /* found it */
		}
	} else {
		wl_list_for_each_reverse(c, &sel->link, link) {
			if (&c->link == &clients)
				continue; /* wrap past the sentinel node */
			if (VISIBLEON(c, selmon))
				break; /* found it */
		}
	}
	/* If only one client is visible on selmon, then c == sel */
	focusclient(c, 1);
	/* infinite_canvas */
	if (selmon && c) {
		Arg ca = {.v = c};
		centerwindow(&ca);
	}
	/* infinite_canvas_end */
}

/* Focus the nearest visible window in a direction (0=left, 1=right, 2=up,
 * 3=down -- same convention as movecanvas()) and center it on the monitor. */
void
focusdir(const Arg *arg)
{
	Client *c, *best = NULL, *sel = focustop(selmon);
	long bestscore = 0;
	int scx, scy;

	if (!sel || !selmon || (sel->isfullscreen && !client_has_children(sel)))
		return;

	scx = sel->geom.x + sel->geom.width / 2;
	scy = sel->geom.y + sel->geom.height / 2;

	wl_list_for_each(c, &clients, link) {
		long prim, perp, score;
		int dx, dy;

		if (c == sel || !VISIBLEON(c, selmon))
			continue;

		dx = c->geom.x + c->geom.width / 2 - scx;
		dy = c->geom.y + c->geom.height / 2 - scy;

		switch (arg->i) {
		case 0: prim = -dx; perp = dy; break;
		case 1: prim =  dx; perp = dy; break;
		case 2: prim = -dy; perp = dx; break;
		case 3: prim =  dy; perp = dx; break;
		default: return;
		}
		if (prim <= 0)
			continue;

		/* nearest along the axis, penalizing sideways offset */
		perp = labs(perp) * 2;
		score = prim * prim + perp * perp;
		if (!best || score < bestscore) {
			best = c;
			bestscore = score;
		}
	}

	if (!best)
		return;
	focusclient(best, 1);
	{
		Arg ca = {.v = best};
		centerwindow(&ca);
	}
}

/* We probably should change the name of this: it sounds like it
 * will focus the topmost client of this mon, when actually will
 * only return that client */
Client *
focustop(Monitor *m)
{
	Client *c;
	wl_list_for_each(c, &fstack, flink) {
		if (VISIBLEON(c, m))
			return c;
	}
	return NULL;
}

void
fullscreennotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, fullscreen);
	setfullscreen(c, client_wants_fullscreen(c));
}

void
gpureset(struct wl_listener *listener, void *data)
{
	struct wlr_renderer *old_drw = drw;
	struct wlr_allocator *old_alloc = alloc;
	struct Monitor *m;
	if (!(drw = wlr_renderer_autocreate(backend)))
		die("couldn't recreate renderer");

	if (!(alloc = wlr_allocator_autocreate(backend, drw)))
		die("couldn't recreate allocator");

	wl_list_remove(&gpu_reset.link);
	wl_signal_add(&drw->events.lost, &gpu_reset);

	wlr_compositor_set_renderer(compositor, drw);

	wl_list_for_each(m, &mons, link) {
		wlr_output_init_render(m->wlr_output, alloc, drw);
	}

	wlr_allocator_destroy(old_alloc);
	wlr_renderer_destroy(old_drw);
}

void
handlesig(int signo)
{
	if (signo == SIGCHLD)
		while (waitpid(-1, NULL, WNOHANG) > 0);
	else if (signo == SIGINT || signo == SIGTERM)
		quit(NULL);
}

void
inputdevice(struct wl_listener *listener, void *data)
{
	/* This event is raised by the backend when a new input device becomes
	 * available. */
	struct wlr_input_device *device = data;
  /* tablet-input */
  struct wlr_tablet_pad *pad = NULL;
  /* tablet-input end */
	uint32_t caps;

	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		createkeyboard(wlr_keyboard_from_input_device(device));
		break;
	case WLR_INPUT_DEVICE_POINTER:
		createpointer(wlr_pointer_from_input_device(device));
		trackinputdevice(device);
		break;
  /* tablet-input */
  case WLR_INPUT_DEVICE_TABLET:
		createtablet(device);
		trackinputdevice(device);
		break;
	case WLR_INPUT_DEVICE_TABLET_PAD:
		pad = wlr_tablet_pad_from_input_device(device);
		tablet_pad = wlr_tablet_pad_create(tablet_mgr, seat, device);
		wl_signal_add(&pad->events.button,  &tablet_pad_button);
		wl_signal_add(&device->events.destroy, &tablet_pad_destroy);
		trackinputdevice(device);
		break;
  /* tablet-input end */
	default:
		/* TODO handle other input device types */
		break;
	}

	/* We need to let the wlr_seat know what our capabilities are, which is
	 * communiciated to the client. In loom we always have a cursor, even if
	 * there are no pointer devices, so we always include that capability. */
	/* TODO do we actually require a cursor? */
	caps = WL_SEAT_CAPABILITY_POINTER;
	if (!wl_list_empty(&kb_group->wlr_group->devices))
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	wlr_seat_set_capabilities(seat, caps);
}

int
keybinding(uint32_t mods, xkb_keysym_t sym)
{
	/*
	 * Here we handle compositor keybindings. This is when the compositor is
	 * processing keys, rather than passing them on to the client for its own
	 * processing.
	 */
	const Key *k;
	size_t ki;
	for (ki = 0; ki < config.nkeys; ki++) {
		k = &keys[ki];
		if (CLEANMASK(mods) == CLEANMASK(k->mod)
				&& xkb_keysym_to_lower(sym) == xkb_keysym_to_lower(k->keysym)
				&& k->func) {
			k->func(&k->arg);
			return 1;
		}
	}
	return 0;
}

void
keypress(struct wl_listener *listener, void *data)
{
	int i;
	/* This event is raised when a key is pressed or released. */
	KeyboardGroup *group = wl_container_of(listener, group, key);
	struct wlr_keyboard_key_event *event = data;

	/* Translate libinput keycode -> xkbcommon */
	uint32_t keycode = event->keycode + 8;
	/* Get a list of keysyms based on the keymap for this keyboard */
	const xkb_keysym_t *syms;
	int nsyms = xkb_state_key_get_syms(
			group->wlr_group->keyboard.xkb_state, keycode, &syms);

	int handled = 0;
	uint32_t mods = wlr_keyboard_get_modifiers(&group->wlr_group->keyboard);

	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);

	/* pop-up menu: takes every key while it is open */
	if (menukeypress(group, event, syms, nsyms, mods))
		return;

	/* On _press_ if there is no active screen locker,
	 * attempt to process a compositor keybinding. */
	if (!locked && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		for (i = 0; i < nsyms; i++)
			handled = keybinding(mods, syms[i]) || handled;

		/* Layout-independent bindings: if nothing matched, retry with the
		 * keysym this key produces in the first (base) layout at the same
		 * shift level, so binds keep working in e.g. a Cyrillic layout. */
		if (!handled) {
			struct xkb_state *st = group->wlr_group->keyboard.xkb_state;
			struct xkb_keymap *km = group->wlr_group->keyboard.keymap;
			xkb_layout_index_t lay = xkb_state_key_get_layout(st, keycode);
			xkb_level_index_t lvl = xkb_state_key_get_level(st, keycode, lay);
			const xkb_keysym_t *bsyms = NULL;
			int nb = 0;
			if (lay != 0 && km && lvl != XKB_LEVEL_INVALID)
				nb = xkb_keymap_key_get_syms_by_level(km, keycode, 0, lvl, &bsyms);
			for (i = 0; i < nb; i++)
				handled = keybinding(mods, bsyms[i]) || handled;
			if (handled) {
				syms = bsyms;
				nsyms = nb;
			}
		}
	}

	if (handled && group->wlr_group->keyboard.repeat_info.delay > 0) {
		group->mods = mods;
		group->keysyms = syms;
		group->nsyms = nsyms;
		wl_event_source_timer_update(group->key_repeat_source,
				group->wlr_group->keyboard.repeat_info.delay);
	} else {
		group->nsyms = 0;
		wl_event_source_timer_update(group->key_repeat_source, 0);
	}

	if (handled)
		return;

	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	/* Pass unhandled keycodes along to the client. */
	wlr_seat_keyboard_notify_key(seat, event->time_msec,
			event->keycode, event->state);
}

void
keypressmod(struct wl_listener *listener, void *data)
{
	/* This event is raised when a modifier key, such as shift or alt, is
	 * pressed. We simply communicate this to the client. */
	KeyboardGroup *group = wl_container_of(listener, group, modifiers);

	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	/* Send modifiers to the client. */
	wlr_seat_keyboard_notify_modifiers(seat,
			&group->wlr_group->keyboard.modifiers);
}

int
keyrepeat(void *data)
{
	KeyboardGroup *group = data;
	int i;
	if (!group->nsyms || group->wlr_group->keyboard.repeat_info.rate <= 0)
		return 0;

	/* a key repeating for the menu must not turn into a key binding if the
	 * menu closes meanwhile */
	if (group->menu_repeat && !menu_is_open()) {
		group->nsyms = 0;
		group->menu_repeat = 0;
		return 0;
	}

	wl_event_source_timer_update(group->key_repeat_source,
			1000 / group->wlr_group->keyboard.repeat_info.rate);

	for (i = 0; i < group->nsyms; i++) {
		if (group->menu_repeat)
			menu_key(group->keysyms[i]);
		else
			keybinding(group->mods, group->keysyms[i]);
	}

	return 0;
}

void
killclient(const Arg *arg)
{
	Client *sel = focustop(selmon);
	if (sel)
		client_send_close(sel);
}

/* ------------------------------------------------------------------ */
/* pop-up menu (menu.c)                                                */
/* ------------------------------------------------------------------ */

/* 1 when the keyboard focus is on an ordinary window (not on a layer-shell
 * surface such as a launcher, which must keep its focus) */
static int
keyboard_on_client(void)
{
	Client *fc = NULL;
	int type = toplevel_from_wlr_surface(seat->keyboard_state.focused_surface,
			&fc, NULL);

	return fc && type != LayerShell && !client_is_unmanaged(fc);
}

/* ---- "close window": point at a window and click it ---- */

/* colours a window has when it is not highlighted */
static void
killpick_unhighlight(Client *c)
{
	if (!c)
		return;
	if (c->isurgent)
		client_set_state(c, TitleUrgent);
	else if (c->mon && c == focustop(c->mon))
		client_set_state(c, TitleFocused);
	else
		client_set_state(c, TitleUnfocused);
}

static void
killpick_end(void)
{
	killpick_unhighlight(killpick_hover);
	killpick_hover = NULL;
	killpick = 0;
	motionnotify(0, NULL, 0, 0, 0, 0); /* pointer focus and cursor image back */
}

/* follow the pointer: the window under it gets the urgent colours */
static void
killpick_update(void)
{
	Client *c = NULL;

	xytonode(cursor->x, cursor->y, NULL, &c, NULL, NULL, NULL);
	if (c && client_is_unmanaged(c))
		c = NULL;
	if (c == killpick_hover)
		return;
	killpick_unhighlight(killpick_hover);
	killpick_hover = c;
	if (c)
		client_set_state(c, TitleUrgent);
}

static void
menu_host_pick_window(void)
{
	killpick = 1;
	killpick_hover = NULL;
	cursor_mode = CurNormal;
	wlr_seat_pointer_notify_clear_focus(seat);
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "crosshair");
	killpick_update();
}

/* a click while picking: left closes the window under the pointer, any other
 * button cancels */
static void
killpick_button(uint32_t button, int pressed)
{
	Client *c = killpick_hover;

	if (!pressed)
		return;
	if (button == BTN_LEFT && !c)
		return; /* a click on the bare desktop: keep waiting */
	killpick_unhighlight(c);
	killpick_hover = NULL;
	if (button == BTN_LEFT)
		client_send_close(c);
	killpick_end();
}

/* goes through spawn(), so programs started from the menu get the same
 * treatment as those started from a key binding (spawn lock, spawn region) */
static void
menu_host_launch(const char *command)
{
	const char *argv[] = { "/bin/sh", "-c", command, NULL };
	Arg arg = { .v = argv };

	spawn(&arg);
}

/* Run a shell command without the interactive spawn lock: volume and
 * brightness keys must fire every time, even while an app is launching. */
static void
shellcmd(const Arg *arg)
{
	const char **argv = arg && arg->v ? (const char **)arg->v : NULL;
	pid_t pid;

	if (!argv || !argv[0])
		return;
	pid = fork();
	if (pid < 0)
		return;
	if (pid == 0) {
		dup2(STDERR_FILENO, STDOUT_FILENO);
		setsid();
		execvp(argv[0], (char *const *)argv);
		die("run: execvp %s:", argv[0]);
	}
}

/* the pointer was ours while the menu was open: hand it back to whatever is
 * under it now */
static void
menu_host_closed(void)
{
	motionnotify(0, NULL, 0, 0, 0, 0);
}

static const MenuHost menu_host = {
	.pick_window = menu_host_pick_window,
	.launch = menu_host_launch,
	.closed = menu_host_closed,
};

/* Open the menu under the cursor.  Bound to a key or a mouse button with the
 * action "menu". */
void
menuopen(const Arg *arg)
{
	Monitor *m;

	(void)arg;
	if (menu_is_open()) /* a held key binding repeats: do not reopen */
		return;
	if (locked || killpick)
		return;
	/* A pending spawn region would make spawn() refuse to start anything the
	 * menu launches (and keep the menu from opening at all).  Opening the menu
	 * abandons that prompt and shows the waiting window at its current size. */
	if (waiting_geo_client || spawnregion_active
			|| cursor_mode == CurSpawnRegion)
		spawnregion_cancel();
	/* drags still block the menu */
	if (cursor_mode == CurMove || cursor_mode == CurResize)
		return;
	if (!(m = xytomon(cursor->x, cursor->y)))
		m = selmon;
	if (!m)
		return;

	menu_open((int)cursor->x, (int)cursor->y, &m->m);
	if (!menu_is_open())
		return;
	/* the menu owns the pointer now: clients must not see it */
	cursor_mode = CurNormal;
	wlr_seat_pointer_notify_clear_focus(seat);
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
}

/* Keyboard while the menu is open: every key goes to the menu.  Returns 1 when
 * the event was consumed. */
static int
menukeypress(KeyboardGroup *group, struct wlr_keyboard_key_event *event,
		const xkb_keysym_t *syms, int nsyms, uint32_t mods)
{
	/* keys whose press the menu took: their release must not reach a client */
	static unsigned char swallowed[KEY_MAX + 1];
	int i, known = 0;

	if (event->keycode > KEY_MAX)
		return 0;

	if (event->state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		if (!swallowed[event->keycode])
			return 0;
		swallowed[event->keycode] = 0;
		group->nsyms = 0;
		group->menu_repeat = 0;
		wl_event_source_timer_update(group->key_repeat_source, 0);
		return 1;
	}

	if (killpick && !menu_is_open()) {
		/* only Escape is ours while picking, the rest are ordinary keys */
		for (i = 0; i < nsyms; i++)
			if (syms[i] == XKB_KEY_Escape) {
				swallowed[event->keycode] = 1;
				killpick_end();
				return 1;
			}
		return 0;
	}
	if (!menu_is_open())
		return 0;
	/* Ctrl+Alt+Fn must keep switching VT even with the menu open */
	if ((mods & (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT))
			== (WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT))
		return 0;

	for (i = 0; i < nsyms && !known; i++)
		known = menu_key(syms[i]);
	if (!known && menu_is_open()) {
		/* Printable text goes to the menu filter in the active layout. */
		char text[32];
		uint32_t keycode = event->keycode + 8;
		struct xkb_state *st = group->wlr_group->keyboard.xkb_state;

		if (xkb_state_key_get_utf8(st, keycode, text, sizeof(text)) > 0)
			known = menu_text(text);
	}
	if (!known && menu_is_open()) {
		/* layout-independent fallback for special keys in other layouts */
		struct xkb_state *st = group->wlr_group->keyboard.xkb_state;
		struct xkb_keymap *km = group->wlr_group->keyboard.keymap;
		uint32_t keycode = event->keycode + 8;
		xkb_layout_index_t lay = xkb_state_key_get_layout(st, keycode);
		xkb_level_index_t lvl = xkb_state_key_get_level(st, keycode, lay);
		const xkb_keysym_t *bsyms = NULL;
		int nb = 0;

		if (lay != 0 && km && lvl != XKB_LEVEL_INVALID)
			nb = xkb_keymap_key_get_syms_by_level(km, keycode, 0, lvl, &bsyms);
		for (i = 0; i < nb && !known; i++) {
			known = menu_key(bsyms[i]);
			if (known) {
				syms = bsyms;
				nsyms = nb;
			}
		}
	}
	swallowed[event->keycode] = 1;

	if (known && menu_is_open() && menu_key_repeats(syms[0])
			&& group->wlr_group->keyboard.repeat_info.delay > 0) {
		group->mods = mods;
		group->keysyms = syms;
		group->nsyms = nsyms;
		group->menu_repeat = 1;
		wl_event_source_timer_update(group->key_repeat_source,
				group->wlr_group->keyboard.repeat_info.delay);
	} else {
		group->nsyms = 0;
		group->menu_repeat = 0;
		wl_event_source_timer_update(group->key_repeat_source, 0);
	}
	return 1;
}

void
locksession(struct wl_listener *listener, void *data)
{
	struct wlr_session_lock_v1 *session_lock = data;
	SessionLock *lock;
	menu_close();
	if (killpick)
		killpick_end();
	wlr_scene_node_set_enabled(&locked_bg->node, 1);
	if (cur_lock) {
		wlr_session_lock_v1_destroy(session_lock);
		return;
	}
	lock = session_lock->data = ecalloc(1, sizeof(*lock));
	focusclient(NULL, 0);

	lock->scene = wlr_scene_tree_create(layers[LyrBlock]);
	cur_lock = lock->lock = session_lock;
	locked = 1;

	LISTEN(&session_lock->events.new_surface, &lock->new_surface, createlocksurface);
	LISTEN(&session_lock->events.destroy, &lock->destroy, destroysessionlock);
	LISTEN(&session_lock->events.unlock, &lock->unlock, unlocksession);

	wlr_session_lock_v1_send_locked(session_lock);
}

static uint64_t
eve_monotonic_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void
openanim_buffers(struct wlr_scene_buffer *buf, int sx, int sy, void *data)
{
	Client *c = data;
	double t, k;
	int tw, th;
	(void)sx;
	(void)sy;
	if (!c || !buf->buffer || c != openanim_client || !openanim_running)
		return;

	t = (double)(eve_monotonic_ms() - openanim_start_ms) / 140.0;
	if (t < 0.0)
		t = 0.0;
	if (t > 1.0)
		t = 1.0;

	/* Subtle 94% -> 100% ease-out. */
	k = 0.94 + 0.06 * (1.0 - pow(1.0 - t, 3.0));
	if (t >= 1.0) {
		wlr_scene_buffer_set_dest_size(buf, 0, 0);
		wlr_scene_buffer_set_opacity(buf, 1.0f);
		return;
	}

	tw = MAX(1, (int)llround((double)buf->buffer->width * k));
	th = MAX(1, (int)llround((double)buf->buffer->height * k));
	wlr_scene_buffer_set_dest_size(buf, tw, th);
	wlr_scene_buffer_set_opacity(buf, (float)k);
}

static int
openanim_tick(void *data)
{
	Client *c = openanim_client; /* not `data`: that is only the first window ever opened */
	uint64_t now;
	(void)data;
	if (!c || !c->scene_surface) {
		openanim_running = 0;
		openanim_client = NULL;
		return 0;
	}

	now = eve_monotonic_ms();
	wlr_scene_node_for_each_buffer(&c->scene_surface->node, openanim_buffers, c);
	if (now - openanim_start_ms >= 140) {
		openanim_running = 0;
		wlr_scene_node_for_each_buffer(&c->scene_surface->node, openanim_buffers, c);
		openanim_client = NULL;
		wl_event_source_timer_update(openanim_timer, 0);
		return 0;
	}
	wl_event_source_timer_update(openanim_timer, 16);
	return 0;
}

static void
start_open_animation(Client *c)
{
	if (!c || !c->scene_surface)
		return;
	if (!openanim_timer)
		openanim_timer = wl_event_loop_add_timer(event_loop, openanim_tick, NULL);
	if (!openanim_timer)
		return;
	/* a window still animating when the next one opens is put to rest first */
	if (openanim_running && openanim_client && openanim_client != c
			&& openanim_client->scene_surface) {
		openanim_start_ms = 0; /* t >= 1 */
		wlr_scene_node_for_each_buffer(&openanim_client->scene_surface->node,
				openanim_buffers, openanim_client);
	}
	openanim_client = c;
	openanim_start_ms = eve_monotonic_ms();
	openanim_running = 1;
	wl_event_source_timer_update(openanim_timer, 0);
}

void
mapnotify(struct wl_listener *listener, void *data)
{
	/* Called when the surface is mapped, or ready to display on-screen. */
	Client *p = NULL;
	Client *w, *c = wl_container_of(listener, c, map);
	Monitor *m;
	int i;
  
	/* Create scene tree for this client and its border */
	c->scene = client_surface(c)->data = wlr_scene_tree_create(layers[LyrClient]);
	/* Enabled later by a call to arrange() */
	wlr_scene_node_set_enabled(&c->scene->node, client_is_unmanaged(c));
	c->scene_surface = c->type == XDGShell
			? wlr_scene_xdg_surface_create(c->scene, c->surface.xdg)
			: wlr_scene_subsurface_tree_create(c->scene, client_surface(c));
	c->scene->node.data = c->scene_surface->node.data = c;

	client_get_geometry(c, &c->geom);

	/* Handle unmanaged clients first so we can return prior create borders */
	if (client_is_unmanaged(c)) {
		/* Unmanaged clients always are floating */
		wlr_scene_node_reparent(&c->scene->node, layers[LyrFloat]);
		wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
		client_set_size(c, c->geom.width, c->geom.height);
		if (client_wants_focus(c)) {
			focusclient(c, 1);
			exclusive_focus = c;
		}
		goto unset_fullscreen;
	}

  /* the spawned window has appeared: from here on waiting_geo_client
   * (set below) keeps further spawns blocked until its size is chosen */
  spawn_lock_pid = 0;

  for (i = 0; i < 4; i++) {
    c->inner_border[i] = wlr_scene_rect_create(c->scene, 0, 0,
      c->isurgent ? urgent_inner_border_color : unfocused_inner_border_color);
    c->inner_border[i]->node.data = c;

    c->middle_border[i] = wlr_scene_rect_create(c->scene, 0, 0,
      c->isurgent ? urgent_middle_border_color : unfocused_middle_border_color);
    c->middle_border[i]->node.data = c;

    c->outer_border[i] = wlr_scene_rect_create(c->scene, 0, 0,
      c->isurgent ? urgent_outer_border_color : unfocused_outer_border_color);
    c->outer_border[i]->node.data = c;
  }
  titlebar_create(c);

	/* Tell the client it is tiled on all edges: it then fills exactly the
	 * size we configure (no cell-grid snapping, no client-side shadows),
	 * which is what makes zoomed/resized windows fill their frame. */
	client_set_tiled(c, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);

	/* Initialize client geometry with room for border */
	c->geom.width += 2 * c->bw;
	c->geom.height += 2 * c->bw + c->th;

	/* Insert this client into client lists. */
	wl_list_insert(&clients, &c->link);
	wl_list_insert(&fstack, &c->flink);

	/* Set initial monitor, tags, and focus. Clients that have a parent
	 * keep the same tags and monitor as their parent. */
	if ((p = client_get_parent(c))) {
		setmon(c, p->mon, p->tags);
	} else {
		applyrules(c);
	}
	printstatus();

  /* spawnregion */
  if (!client_is_unmanaged(c)) {
		if (c->isfullscreen || waiting_geo_client) {
			wlr_scene_node_set_enabled(&c->scene->node, 1);
		} else if (has_pending_spawn_geo) {
			has_pending_spawn_geo = 0;
			if (!c->mon)
				c->mon = selmon;
			if (c->mon) {
				struct wlr_box min_hint = {0};
				int bw2 = 2 * (int)c->bw;
				if (pending_spawn_geo.width  < min_hint.width  + bw2 && min_hint.width  > 0)
					pending_spawn_geo.width  = min_hint.width  + bw2;
				if (pending_spawn_geo.height < min_hint.height + bw2 + (int)c->th && min_hint.height > 0)
					pending_spawn_geo.height = min_hint.height + bw2 + (int)c->th;
				c->geom = pending_spawn_geo;
			}
		} else {
			wlr_scene_node_set_enabled(&c->scene->node, 0);
			waiting_geo_client = c;
			spawnregion(NULL);
		}
	}
	/* spawnregion_end */
unset_fullscreen:
	m = c->mon ? c->mon : xytomon(c->geom.x, c->geom.y);
	wl_list_for_each(w, &clients, link) {
		if (w != c && w != p && w->isfullscreen && m == w->mon && (w->tags & c->tags))
			setfullscreen(w, 0);
	}

	/* infinite_canvas: remember the pan active right now as this
	 * window's own natural framing, so focusing it later teleports
	 * back to exactly how it looked when placed -- independent of
	 * whatever other windows' framing happens to be. */
	if (m) {
		int tagidx = getcurrenttag(m);
		c->home_cx = m->canvas[tagidx].cx;
		c->home_cy = m->canvas[tagidx].cy;
	}
	start_open_animation(c);
	if (!client_is_unmanaged(c))
		focus_hold = c;
}

void
maximizenotify(struct wl_listener *listener, void *data)
{
	/* This event is raised when a client would like to maximize itself,
	 * typically because the user clicked on the maximize button on
	 * client-side decorations. eve doesn't support maximization, but
	 * to conform to xdg-shell protocol we still must send a configure.
	 * Since xdg-shell protocol v5 we should ignore request of unsupported
	 * capabilities, just schedule a empty configure when the client uses <5
	 * protocol version
	 * wlr_xdg_surface_schedule_configure() is used to send an empty reply. */
	Client *c = wl_container_of(listener, c, maximize);
	if (c->surface.xdg->initialized
			&& wl_resource_get_version(c->surface.xdg->toplevel->resource)
					< XDG_TOPLEVEL_WM_CAPABILITIES_SINCE_VERSION)
		wlr_xdg_surface_schedule_configure(c->surface.xdg);
}

void
motionabsolute(struct wl_listener *listener, void *data)
{
	/* This event is forwarded by the cursor when a pointer emits an _absolute_
	 * motion event, from 0..1 on each axis. This happens, for example, when
	 * wlroots is running under a Wayland window rather than KMS+DRM, and you
	 * move the mouse over the window. You could enter the window from any edge,
	 * so we have to warp the mouse there. Also, some hardware emits these events. */
	struct wlr_pointer_motion_absolute_event *event = data;
	double lx, ly, dx, dy;

	if (!event->time_msec) /* this is 0 with virtual pointers */
		wlr_cursor_warp_absolute(cursor, &event->pointer->base, event->x, event->y);

	wlr_cursor_absolute_to_layout_coords(cursor, &event->pointer->base, event->x, event->y, &lx, &ly);
	dx = lx - cursor->x;
	dy = ly - cursor->y;
	motionnotify(event->time_msec, &event->pointer->base, dx, dy, dx, dy);
}

void
motionnotify(uint32_t time, struct wlr_input_device *device, double dx, double dy,
		double dx_unaccel, double dy_unaccel)
{
	double sx = 0, sy = 0, sx_confined, sy_confined;
	Client *c = NULL, *w = NULL;
	LayerSurface *l = NULL;
	struct wlr_surface *surface = NULL;
	struct wlr_pointer_constraint_v1 *constraint;

	statefile_update(); /* statefile */

	/* Find the client under the pointer and send the event along. */
	xytonode(cursor->x, cursor->y, &surface, &c, &l, &sx, &sy);

	if (cursor_mode == CurPressed && !seat->drag
			&& surface != seat->pointer_state.focused_surface
			&& toplevel_from_wlr_surface(seat->pointer_state.focused_surface, &w, &l) >= 0) {
		c = w;
		surface = seat->pointer_state.focused_surface;
		/* zoom */
		if (l) {
			sx = cursor->x - l->scene->node.x;
			sy = cursor->y - l->scene->node.y;
		} else if (w && w->mon && fabs(w->mon->zoom_scale - 1.0) >= 1e-9) {
			double s = w->mon->zoom_scale;
			int scene_x = (int)llround((double)w->geom.x * s + w->mon->zoom_pan_x);
			int scene_y = (int)llround((double)w->geom.y * s + w->mon->zoom_pan_y);
			int bw_s    = MAX(1, (int)llround((double)w->bw * s));
			int th_s    = (int)llround((double)w->th * s);
			int gw_s    = (int)llround((double)w->geom.width  * s);
			int gh_s    = (int)llround((double)w->geom.height * s);
			int inner_w = MAX(1, gw_s - 2 * bw_s);
			int inner_h = MAX(1, gh_s - 2 * bw_s - th_s);
			double cw   = (double)MAX(1, w->geom.width  - 2 * (int)w->bw);
			double ch   = (double)MAX(1, w->geom.height - 2 * (int)w->bw - (int)w->th);
			sx = (cursor->x - (scene_x + bw_s)) * cw / (double)inner_w;
			sy = (cursor->y - (scene_y + bw_s + th_s)) * ch / (double)inner_h;
		} else {
			sx = cursor->x - w->geom.x;
			sy = cursor->y - w->geom.y;
		}
		/* zoom end */
	}

	/* time is 0 in internal calls meant to restore pointer focus. */
	if (time) {
		wlr_relative_pointer_manager_v1_send_relative_motion(
				relative_pointer_mgr, seat, (uint64_t)time * 1000,
				dx, dy, dx_unaccel, dy_unaccel);

		wl_list_for_each(constraint, &pointer_constraints->constraints, link)
			cursorconstrain(constraint);

		if (active_constraint && cursor_mode != CurResize && cursor_mode != CurMove) {
			toplevel_from_wlr_surface(active_constraint->surface, &c, NULL);
			if (c && active_constraint->surface == seat->pointer_state.focused_surface) {
				sx = cursor->x - c->geom.x - c->bw;
				sy = cursor->y - c->geom.y - c->bw - c->th;
				if (wlr_region_confine(&active_constraint->region, sx, sy,
						sx + dx, sy + dy, &sx_confined, &sy_confined)) {
					dx = sx_confined - sx;
					dy = sy_confined - sy;
				}

				if (active_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED)
					return;
			}
		}

		wlr_cursor_move(cursor, device, dx, dy);
		wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);

		/* Update selmon (even while dragging a window) */
		if (sloppyfocus)
			selmon = xytomon(cursor->x, cursor->y);
	}

	/* Update drag icon's position */
	wlr_scene_node_set_position(&drag_icon->node, (int)round(cursor->x), (int)round(cursor->y));

	/* pop-up menu: the pointer belongs to it while it is open */
	if (menu_is_open()) {
		menu_motion(cursor->x, cursor->y);
		return;
	}
	/* picking a window to close: the pointer is ours, clients do not see it */
	if (killpick) {
		killpick_update();
		return;
	}

	/* If we are currently grabbing the mouse, handle and return */
	if (cursor_mode == CurSpawnRegion) {
		spawnregion_x2 = cursor->x;
		spawnregion_y2 = cursor->y;
		spawnregion_update_rect();
		return;
	}
	if (cursor_mode == CurMove) {
		/* infinite_canvas */
		if (canvas_panning) {
			int tagidx;
			double raw_dx, raw_dy;
			double pdx_f, pdy_f;
			int pdx, pdy;
			Client *pc;
			if (!selmon) {
				canvas_panning = 0;
				cursor_mode = CurNormal;
				wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
				return;
			}
			tagidx = getcurrenttag(selmon);
			raw_dx = cursor->x - canvas_pan_last_x;
			raw_dy = cursor->y - canvas_pan_last_y;
			canvas_pan_last_x = cursor->x;
			canvas_pan_last_y = cursor->y;
			/* zoom */
			if (movecanvasmouse_multiplier_is_affected_by_zoom) {
				double s = selmon->zoom_scale;
				if (fabs(s) < 1e-9) s = 1.0;
				pdx_f = raw_dx * canvas_pan_multiplier / s;
				pdy_f = raw_dy * canvas_pan_multiplier / s;
			} else {
				pdx_f = raw_dx * canvas_pan_multiplier;
				pdy_f = raw_dy * canvas_pan_multiplier;
			}
			/* zoom end */
			canvas_pan_accum_x += (float)pdx_f;
			canvas_pan_accum_y += (float)pdy_f;
			pdx = (int)canvas_pan_accum_x;
			pdy = (int)canvas_pan_accum_y;
			canvas_pan_accum_x -= pdx;
			canvas_pan_accum_y -= pdy;
			if (config.canvassmooth > 0.0 && selmon->wlr_output->enabled) {
				/* eased: the canvas trails the pointer (see cdrag_frame) */
				if (selmon->cdrag_x == 0.0 && selmon->cdrag_y == 0.0) {
					selmon->cdrag_rx = selmon->cdrag_ry = 0.0;
					selmon->cdrag_last_ms = eve_monotonic_ms();
				}
				selmon->cdrag_tag = tagidx;
				selmon->cdrag_x += pdx;
				selmon->cdrag_y += pdy;
				wlr_output_schedule_frame(selmon->wlr_output);
			} else {
				selmon->canvas[tagidx].cx += pdx;
				selmon->canvas[tagidx].cy += pdy;
				wl_list_for_each(pc, &clients, link) {
					if (!VISIBLEON(pc, selmon))
						continue;
					pc->geom.x += pdx;
					pc->geom.y += pdy;
				}
				/* zoom */
				zoom_apply(selmon);
				/* zoom end */
			}
			/* animation: velocity sample for the fling */
			canvas_pan_cum_x += pdx;
			canvas_pan_cum_y += pdy;
			vtrack_add(canvas_pan_cum_x, canvas_pan_cum_y);
			/* animation end */
		} else if (grabc) {
			/* zoom */
			{
				double zmv_s = grabc->mon ? grabc->mon->zoom_scale : 1.0;
				int zmv_nx, zmv_ny;
				if (fabs(zmv_s) < 1e-9) zmv_s = 1.0;
				zmv_nx = (int)llround((cursor->x - grabcx - (grabc->mon ? grabc->mon->zoom_pan_x : 0.0)) / zmv_s);
				zmv_ny = (int)llround((cursor->y - grabcy - (grabc->mon ? grabc->mon->zoom_pan_y : 0.0)) / zmv_s);
				if (grabc->mon)
					snap_edges(grabc, grabc->mon, &zmv_nx, &zmv_ny);
				drag_follow(grabc, zmv_nx, zmv_ny);
				/* animation: velocity sample for the fling */
				vtrack_add(zmv_nx, zmv_ny);
				/* animation end */
			}
			/* zoom end */
		}
		/* infinite_canvas_end */
		return;
	} else if (cursor_mode == CurResize) {
		if (grabc) {
			double rzs = 1.0, rpx = 0.0, rpy = 0.0;
			struct wlr_box geo = resize_start_geo;
			int minw = 1 + 2 * (int)grabc->bw;
			int minh = 1 + 2 * (int)grabc->bw + (int)grabc->th;
			int rdx, rdy;

			if (grabc->mon) {
				rzs = grabc->mon->zoom_scale;
				if (fabs(rzs) < 1e-9) rzs = 1.0;
				rpx = grabc->mon->zoom_pan_x;
				rpy = grabc->mon->zoom_pan_y;
			}
			rdx = (int)llround((cursor->x - rpx) / rzs - resize_start_cwx);
			rdy = (int)llround((cursor->y - rpy) / rzs - resize_start_cwy);

			if (resize_edges & RE_R)
				geo.width = MAX(minw, resize_start_geo.width + rdx);
			if (resize_edges & RE_L) {
				geo.width = MAX(minw, resize_start_geo.width - rdx);
				geo.x = resize_start_geo.x + resize_start_geo.width - geo.width;
			}
			if (resize_edges & RE_B)
				geo.height = MAX(minh, resize_start_geo.height + rdy);
			if (resize_edges & RE_T) {
				geo.height = MAX(minh, resize_start_geo.height - rdy);
				geo.y = resize_start_geo.y + resize_start_geo.height - geo.height;
			}
			if (grabc->mon && (resize_edges & (RE_R | RE_B)))
				resize_magnetically(grabc, grabc->mon, &geo);
			resize_follow(grabc, geo);
		}
		return;
	}

	/* If there's no client surface under the cursor, set the cursor image to a
	 * default. This is what makes the cursor image appear when you move it
	 * off of a client or over its border.
	 * Don't reset the cursor while spawnregion is pending a draw. */
	if (!surface && !seat->drag && !spawnregion_active)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");

	/* the pointer has reached the window that was holding the focus */
	if (time && focus_hold && c == focus_hold)
		focus_hold = NULL;

	/* Focus follows the pointer onto windows only; moving it over the bare
	 * desktop keeps the focus on the last window until another one is entered. */

	/* zoom */
	if (c && !surface && c->mon && fabs(c->mon->zoom_scale - 1.0) >= 1e-9
			&& !titlebar_tab_hit(c, cursor->x, cursor->y))
		surface = client_surface(c);
	/* zoom end */

	pointerfocus(c, surface, sx, sy, time);
}

void
motionrelative(struct wl_listener *listener, void *data)
{
	/* This event is forwarded by the cursor when a pointer emits a _relative_
	 * pointer motion event (i.e. a delta) */
	struct wlr_pointer_motion_event *event = data;
	/* The cursor doesn't move unless we tell it to. The cursor automatically
	 * handles constraining the motion to the output layout, as well as any
	 * special configuration applied for the specific input device which
	 * generated the event. You can pass NULL for the device if you want to move
	 * the cursor around without any input. */
	motionnotify(event->time_msec, &event->pointer->base, event->delta_x, event->delta_y,
			event->unaccel_dx, event->unaccel_dy);
}

void
moveresize(const Arg *arg)
{
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	xytonode(cursor->x, cursor->y, NULL, &grabc, NULL, NULL, NULL);
	if (!grabc || client_is_unmanaged(grabc) || grabc->isfullscreen)
		return;

	resize_snap_x_target = 0;
	resize_snap_y_target = 0;
	/* animation: grabbing a window stops its glide */
	grabc->gliding = 0;
	grabc->dragging = 0;
	snap_stuck_x = snap_stuck_y = 0;
	vtrack_reset();
	/* animation end */
	switch (cursor_mode = arg->ui) {
	case CurMove: {
		/* zoom */
		Monitor *m = grabc->mon;
		double s;
		int mvsx, mvsy;
		s = m ? m->zoom_scale : 1.0;
		if (fabs(s) < 1e-9) s = 1.0;
		mvsx = m ? (int)llround((double)grabc->geom.x * s + m->zoom_pan_x) : grabc->geom.x;
		mvsy = m ? (int)llround((double)grabc->geom.y * s + m->zoom_pan_y) : grabc->geom.y;
		grabcx = (int)round(cursor->x) - mvsx;
		grabcy = (int)round(cursor->y) - mvsy;
		/* zoom end */
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "all-scroll");
		break;
	}
	case CurResize: {
		Monitor *m = grabc->mon;
		double s = 1.0, px = 0.0, py = 0.0, fx, fy;
		const char *shape;

		if (m) {
			s = m->zoom_scale;
			if (fabs(s) < 1e-9) s = 1.0;
			px = m->zoom_pan_x;
			py = m->zoom_pan_y;
		}
		resize_start_geo = grabc->geom;
		resize_start_cwx = (cursor->x - px) / s;
		resize_start_cwy = (cursor->y - py) / s;
		grabc->rs_active = 0;

		/* the window is split in thirds: the pointer picks the edge(s) it is
		 * nearest to; in the middle the nearest corner is taken */
		fx = (resize_start_cwx - grabc->geom.x) / (double)MAX(1, grabc->geom.width);
		fy = (resize_start_cwy - grabc->geom.y) / (double)MAX(1, grabc->geom.height);
		resize_edges = 0;
		if (fx < 1.0 / 3.0) resize_edges |= RE_L;
		else if (fx > 2.0 / 3.0) resize_edges |= RE_R;
		if (fy < 1.0 / 3.0) resize_edges |= RE_T;
		else if (fy > 2.0 / 3.0) resize_edges |= RE_B;
		if (!resize_edges)
			resize_edges = (fx < 0.5 ? RE_L : RE_R) | (fy < 0.5 ? RE_T : RE_B);

		switch (resize_edges) {
		case RE_L:           shape = "w-resize"; break;
		case RE_R:           shape = "e-resize"; break;
		case RE_T:           shape = "n-resize"; break;
		case RE_B:           shape = "s-resize"; break;
		case RE_L | RE_T:    shape = "nw-resize"; break;
		case RE_R | RE_T:    shape = "ne-resize"; break;
		case RE_L | RE_B:    shape = "sw-resize"; break;
		default:             shape = "se-resize"; break;
		}
		wlr_cursor_set_xcursor(cursor, cursor_mgr, shape);
		break;
	}
	}
}

void
outputmgrapply(struct wl_listener *listener, void *data)
{
	struct wlr_output_configuration_v1 *oconfig = data;
	outputmgrapplyortest(oconfig, 0);
}

void
outputmgrapplyortest(struct wlr_output_configuration_v1 *oconfig, int test)
{
	/*
	 * Called when a client such as wlr-randr requests a change in output
	 * configuration. This is only one way that the layout can be changed,
	 * so any Monitor information should be updated by updatemons() after an
	 * output_layout.change event, not here.
	 */
	struct wlr_output_configuration_head_v1 *config_head;
	int ok = 1;

	wl_list_for_each(config_head, &oconfig->heads, link) {
		struct wlr_output *wlr_output = config_head->state.output;
		Monitor *m = wlr_output->data;
		struct wlr_output_state state;

		/* Ensure displays previously disabled by wlr-output-power-management-v1
		 * are properly handled*/
		m->asleep = 0;

		wlr_output_state_init(&state);
		wlr_output_state_set_enabled(&state, config_head->state.enabled);
		if (!config_head->state.enabled)
			goto apply_or_test;

		if (config_head->state.mode)
			wlr_output_state_set_mode(&state, config_head->state.mode);
		else
			wlr_output_state_set_custom_mode(&state,
					config_head->state.custom_mode.width,
					config_head->state.custom_mode.height,
					config_head->state.custom_mode.refresh);

		wlr_output_state_set_transform(&state, config_head->state.transform);
		wlr_output_state_set_scale(&state, config_head->state.scale);
		wlr_output_state_set_adaptive_sync_enabled(&state,
				config_head->state.adaptive_sync_enabled);

apply_or_test:
		ok &= test ? wlr_output_test_state(wlr_output, &state)
				: wlr_output_commit_state(wlr_output, &state);

		/* Don't move monitors if position wouldn't change. This avoids
		 * wlroots marking the output as manually configured.
		 * wlr_output_layout_add does not like disabled outputs */
		if (!test && wlr_output->enabled && (m->m.x != config_head->state.x || m->m.y != config_head->state.y))
			wlr_output_layout_add(output_layout, wlr_output,
					config_head->state.x, config_head->state.y);

		wlr_output_state_finish(&state);
	}

	if (ok)
		wlr_output_configuration_v1_send_succeeded(oconfig);
	else
		wlr_output_configuration_v1_send_failed(oconfig);
	wlr_output_configuration_v1_destroy(oconfig);

	/* https://codeberg.org/dwl/dwl/issues/577 */
	updatemons(NULL, NULL);
}

void
outputmgrtest(struct wl_listener *listener, void *data)
{
	struct wlr_output_configuration_v1 *oconfig = data;
	outputmgrapplyortest(oconfig, 1);
}

void
pointerfocus(Client *c, struct wlr_surface *surface, double sx, double sy,
		uint32_t time)
{
	struct timespec now;

	/* The second test catches a window that got the pointer back without the
	 * keyboard (after the menu or the window picker closed, or after the
	 * focus was dropped over the desktop): it is focused on the next motion. */
	if (sloppyfocus && time && c && !client_is_unmanaged(c) && !focus_hold
			&& (surface != seat->pointer_state.focused_surface
				|| (surface && !exclusive_focus && !seat->drag
					&& client_surface(c) != seat->keyboard_state.focused_surface
					&& (!seat->keyboard_state.focused_surface
						|| keyboard_on_client()))))
		focusclient(c, 1);

	/* If surface is NULL, clear pointer focus */
	if (!surface) {
		wlr_seat_pointer_notify_clear_focus(seat);
		return;
	}

	if (!time) {
		clock_gettime(CLOCK_MONOTONIC, &now);
		time = now.tv_sec * 1000 + now.tv_nsec / 1000000;
	}

	/* Let the client know that the mouse cursor has entered one
	 * of its surfaces, and make keyboard focus follow if desired.
	 * wlroots makes this a no-op if surface is already focused */
	wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
	wlr_seat_pointer_notify_motion(seat, time, sx, sy);
}

void
printstatus(void)
{
	Monitor *m = NULL;
	Client *c;
	uint32_t occ, urg, sel;

	wl_list_for_each(m, &mons, link) {
		occ = urg = 0;
		wl_list_for_each(c, &clients, link) {
			if (c->mon != m)
				continue;
			occ |= c->tags;
			if (c->isurgent)
				urg |= c->tags;
		}
		if ((c = focustop(m))) {
			printf("%s title %s\n", m->wlr_output->name, client_get_title(c));
			printf("%s appid %s\n", m->wlr_output->name, client_get_appid(c));
			printf("%s fullscreen %d\n", m->wlr_output->name, c->isfullscreen);
			printf("%s floating 1\n", m->wlr_output->name);
			sel = c->tags;
		} else {
			printf("%s title \n", m->wlr_output->name);
			printf("%s appid \n", m->wlr_output->name);
			printf("%s fullscreen \n", m->wlr_output->name);
			printf("%s floating \n", m->wlr_output->name);
			sel = 0;
		}

		printf("%s selmon %u\n", m->wlr_output->name, m == selmon);
		printf("%s tags %"PRIu32" %"PRIu32" %"PRIu32" %"PRIu32"\n",
			m->wlr_output->name, occ, m->tagset[m->seltags], sel, urg);
	}
	fflush(stdout);
}

void
powermgrsetmode(struct wl_listener *listener, void *data)
{
	struct wlr_output_power_v1_set_mode_event *event = data;
	struct wlr_output_state state = {0};
	Monitor *m = event->output->data;

	if (!m)
		return;

	m->gamma_lut_changed = 1; /* Reapply gamma LUT when re-enabling the output */
	wlr_output_state_set_enabled(&state, event->mode);
	wlr_output_commit_state(m->wlr_output, &state);

	m->asleep = !event->mode;
	updatemons(NULL, NULL);
}

void
quit(const Arg *arg)
{
	wl_display_terminate(dpy);
}

void
rendermon(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, frame);
	struct wlr_output_state pending = {0};
	struct timespec now;

	/* zoom */
	zoom_frame(m);
	/* zoom end */

	/* animation */
	anim_frame(m);
	/* animation end */

	/* zoom */
	if (fabs(m->zoom_scale - 1.0) > 1e-5)
		zoom_apply(m);
	/* zoom end */

	statefile_update(); /* statefile */

	/* Build the complete scene state first, then hand that fully-rendered state
	 * to the output backend.  This separates rendering from DRM submission and
	 * lets wlroots apply its explicit-sync state when the backend supports it.
	 * It is the closest wlroots-native equivalent to waiting for frame
	 * completion before queueing the next frame. */
	if (!wlr_scene_output_build_state(m->scene_output, &pending, NULL))
		goto skip;
	if (!wlr_output_commit_state(m->wlr_output, &pending))
		wlr_log(WLR_ERROR, "Failed to commit rendered frame on %s", m->wlr_output->name);

skip:
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_scene_output_send_frame_done(m->scene_output, &now);
	wlr_output_state_finish(&pending);
}

void
requestdecorationmode(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_decoration_mode);
	if (c->surface.xdg->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(c->decoration,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

void
requeststartdrag(struct wl_listener *listener, void *data)
{
	struct wlr_seat_request_start_drag_event *event = data;

	if (wlr_seat_validate_pointer_grab_serial(seat, event->origin,
			event->serial))
		wlr_seat_start_pointer_drag(seat, event->drag, event->serial);
	else
		wlr_data_source_destroy(event->drag->source);
}

void
requestmonstate(struct wl_listener *listener, void *data)
{
	struct wlr_output_event_request_state *event = data;
	wlr_output_commit_state(event->output, event->state);
	updatemons(NULL, NULL);
}

void
resize(Client *c, struct wlr_box geo, int interact)
{
	struct wlr_box *bbox;
	struct wlr_box clip;

	if (!c->mon || !client_surface(c)->mapped)
		return;

	bbox = interact ? &sgeom : &c->mon->w;

	client_set_bounds(c, geo.width, geo.height);
	c->geom = geo;
	/* zoom */
	if (c->mon && fabs(c->mon->zoom_scale - 1.0) >= 1e-9) {
		c->geom.width  = MAX(1 + 2 * (int)c->bw, c->geom.width);
		c->geom.height = MAX(1 + 2 * (int)c->bw + (int)c->th, c->geom.height);
	} else
	/* zoom end */
	if (cursor_mode == CurResize)
		applybounds(c, bbox);

	/* zoom */
	zoom_update_scene_client(c);
	/* zoom end */

	c->resize = client_set_size(c, c->geom.width - 2 * c->bw,
			c->geom.height - 2 * c->bw - c->th);
	client_get_clip(c, &clip);
	wlr_scene_subsurface_tree_set_clip(&c->scene_surface->node, &clip);
}

void
run(char *startup_cmd)
{
	/* Add a Unix socket to the Wayland display. */
	const char *socket = wl_display_add_socket_auto(dpy);
	if (!socket)
		die("startup: display_add_socket_auto");
	setenv("WAYLAND_DISPLAY", socket, 1);

	/* Start the backend. This will enumerate outputs and inputs, become the DRM
	 * master, etc */
	if (!wlr_backend_start(backend))
		die("startup: backend_start");

	/* autostart: each command from config.lua gets its own shell, independent
	 * of the spawn lock used for interactive launches */
	{
		size_t i;
		pid_t pid;

		for (i = 0; i < config.n_autostart; i++) {
			pid = fork();
			if (pid < 0)
				continue;
			if (pid == 0) {
				dup2(STDERR_FILENO, STDOUT_FILENO);
				setsid();
				execl("/bin/sh", "/bin/sh", "-c",
						config.autostart[i], NULL);
				die("autostart: execl %s:", config.autostart[i]);
			}
		}
	}

	/* Now that the socket exists and the backend is started, run the startup command */
	if (startup_cmd) {
		int piperw[2];
		if (pipe(piperw) < 0)
			die("startup: pipe:");
		if ((child_pid = fork()) < 0)
			die("startup: fork:");
		if (child_pid == 0) {
			setsid();
			dup2(piperw[0], STDIN_FILENO);
			close(piperw[0]);
			close(piperw[1]);
			execl("/bin/sh", "/bin/sh", "-c", startup_cmd, NULL);
			die("startup: execl:");
		}
		dup2(piperw[1], STDOUT_FILENO);
		close(piperw[1]);
		close(piperw[0]);
	}

	/* Mark stdout as non-blocking to avoid the startup script
	 * causing loom to freeze when a user neither closes stdin
	 * nor consumes standard input in his startup script */

	if (fd_set_nonblock(STDOUT_FILENO) < 0)
		close(STDOUT_FILENO);

	printstatus();

	/* At this point the outputs are initialized, choose initial selmon based on
	 * cursor position, and set default cursor image */
	selmon = xytomon(cursor->x, cursor->y);

	/* TODO hack to get cursor to display in its initial location (100, 100)
	 * instead of (0, 0) and then jumping. Still may not be fully
	 * initialized, as the image/coordinates are not transformed for the
	 * monitor when displayed here */
	wlr_cursor_warp_closest(cursor, NULL, cursor->x, cursor->y);
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");

	/* Run the Wayland event loop. This does not return until you exit the
	 * compositor. Starting the backend rigged up all of the necessary event
	 * loop configuration to listen to libinput events, DRM events, generate
	 * frame events at the refresh rate, and so on. */
	wl_display_run(dpy);
}

void
setcursor(struct wl_listener *listener, void *data)
{
	/* This event is raised by the seat when a client provides a cursor image */
	struct wlr_seat_pointer_request_set_cursor_event *event = data;
	/* If we're "grabbing" the cursor, don't use the client's image, we will
	 * restore it after "grabbing" sending a leave event, followed by a enter
	 * event, which will result in the client requesting set the cursor surface */
  if (spawnregion_active)
		return;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	/* This can be sent by any client, so we check to make sure this one
	 * actually has pointer focus first. If so, we can tell the cursor to
	 * use the provided surface as the cursor image. It will set the
	 * hardware cursor on the output that it's currently on and continue to
	 * do so as the cursor moves between outputs. */
	if (event->seat_client == seat->pointer_state.focused_client)
		wlr_cursor_set_surface(cursor, event->surface,
				event->hotspot_x, event->hotspot_y);
}

void
setcursorshape(struct wl_listener *listener, void *data)
{
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;

  if (spawnregion_active)
		return;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	/* This can be sent by any client, so we check to make sure this one
	 * actually has pointer focus first. If so, we can tell the cursor to
	 * use the provided cursor shape. */
	if (event->seat_client == seat->pointer_state.focused_client)
		wlr_cursor_set_xcursor(cursor, cursor_mgr,
				wlr_cursor_shape_v1_name(event->shape));
}

void
setfullscreen(Client *c, int fullscreen)
{
	if (c->isfakefullscreen)
		return; /* avoid clobbering c->prev while fake fullscreen owns it */
	c->isfullscreen = fullscreen;
	if (!c->mon || !client_surface(c)->mapped)
		return;

	client_apply_decoration(c, !fullscreen);

	client_set_fullscreen(c, fullscreen);
	wlr_scene_node_reparent(&c->scene->node, layers[c->isfullscreen
			? LyrFS : LyrClient]);

	if (fullscreen) {
		c->prev = c->geom;
		resize(c, c->mon->m, 0);
	} else {
		/* Client positions are set by the user and cannot be recalculated */
		resize(c, c->prev, 0);
	}
	arrange(c->mon);
	printstatus();
}

void
setmon(Client *c, Monitor *m, uint32_t newtags)
{
	Monitor *oldmon = c->mon;

	if (oldmon == m)
		return;
	c->mon = m;
	c->prev = c->geom;

	/* Scene graph sends surface leave/enter events on move and resize */
	if (oldmon)
		arrange(oldmon);
	if (m) {
		/* Make sure window actually overlaps with the monitor */
		resize(c, c->geom, 0);
		c->tags = newtags ? newtags : m->tagset[m->seltags]; /* assign tags of target monitor */
		if (CENTER_NEW_WINDOWS) {
			c->prev.x = (m->w.width - c->prev.width) / 2 + m->m.x;
			c->prev.y = (m->w.height - c->prev.height) / 2 + m->m.y;
		}
		setfullscreen(c, c->isfullscreen); /* This will call arrange(c->mon) */
		/* infinite_canvas: this window's home pan was captured under the
		 * OLD monitor's independent canvas scale; that's meaningless on
		 * the new monitor, so re-anchor it here exactly like a freshly
		 * placed window (see mapnotify()), or bringintoview() will
		 * compute a wrong/garbage shift for this window going forward. */
		{
			int tagidx = getcurrenttag(m);
			c->home_cx = m->canvas[tagidx].cx;
			c->home_cy = m->canvas[tagidx].cy;
		}
	}
	focusclient(focustop(selmon), 1);
}

void
setpsel(struct wl_listener *listener, void *data)
{
	/* This event is raised by the seat when a client wants to set the selection,
	 * usually when the user copies something. wlroots allows compositors to
	 * ignore such requests if they so choose, but in loom we always honor them
	 */
	struct wlr_seat_request_set_primary_selection_event *event = data;
	wlr_seat_set_primary_selection(seat, event->source, event->serial);
}

void
setsel(struct wl_listener *listener, void *data)
{
	/* This event is raised by the seat when a client wants to set the selection,
	 * usually when the user copies something. wlroots allows compositors to
	 * ignore such requests if they so choose, but in loom we always honor them
	 */
	struct wlr_seat_request_set_selection_event *event = data;
	wlr_seat_set_selection(seat, event->source, event->serial);
}

void
setup(void)
{
	int drm_fd, i, sig[] = {SIGCHLD, SIGINT, SIGTERM, SIGPIPE};
	struct sigaction sa = {.sa_flags = SA_RESTART, .sa_handler = handlesig};
	sigemptyset(&sa.sa_mask);

	for (i = 0; i < (int)LENGTH(sig); i++)
		sigaction(sig[i], &sa, NULL);

	wlr_log_init(log_level, NULL);

	if (titlebar_font_load(titlebar_font) != 0)
		wlr_log(WLR_ERROR, "titlebar: cannot load font \"%s\"", titlebar_font);

	/* The Wayland display is managed by libwayland. It handles accepting
	 * clients from the Unix socket, managing Wayland globals, and so on. */
	dpy = wl_display_create();
	event_loop = wl_display_get_event_loop(dpy);
	titlebar_timer = wl_event_loop_add_timer(event_loop, titlebar_tick, NULL);
	if (titlebar_timer)
		wl_event_source_timer_update(titlebar_timer, TITLEBAR_TICK_MS);
	wl_list_init(&input_devices);
	wl_event_loop_add_signal(event_loop, SIGHUP, reloadconfigsignal, NULL);
	config_watch_start(event_loop, reloadconfigwatch);

	/* The backend is a wlroots feature which abstracts the underlying input and
	 * output hardware. The autocreate option will choose the most suitable
	 * backend based on the current environment, such as opening an X11 window
	 * if an X11 server is running. */
	if (!(backend = wlr_backend_autocreate(event_loop, &session)))
		die("couldn't create backend");

	/* Initialize the scene graph used to lay out windows */
	scene = wlr_scene_create();
	root_bg = wlr_scene_rect_create(&scene->tree, 0, 0, rootcolor);
	for (i = 0; i < NUM_LAYERS; i++)
		layers[i] = wlr_scene_tree_create(&scene->tree);
	drag_icon = wlr_scene_tree_create(&scene->tree);
	wlr_scene_node_place_below(&drag_icon->node, &layers[LyrBlock]->node);
	/* the pop-up menu lives in the topmost layer, above everything but the
	 * session lock (which closes it) */
	menu_init(event_loop, layers[LyrBlock], &menu_host);

	/* Autocreates a renderer, either Pixman, GLES2 or Vulkan for us. The user
	 * can also specify a renderer using the WLR_RENDERER env var.
	 * The renderer is responsible for defining the various pixel formats it
	 * supports for shared memory, this configures that for clients. */
	if (!(drw = wlr_renderer_autocreate(backend)))
		die("couldn't create renderer");
	wl_signal_add(&drw->events.lost, &gpu_reset);

	/* Create shm, drm and linux_dmabuf interfaces by ourselves.
	 * The simplest way is to call:
	 *      wlr_renderer_init_wl_display(drw);
	 * but we need to create the linux_dmabuf interface manually to integrate it
	 * with wlr_scene. */
	wlr_renderer_init_wl_shm(drw, dpy);

	if (wlr_renderer_get_texture_formats(drw, WLR_BUFFER_CAP_DMABUF)) {
		wlr_drm_create(dpy, drw);
		wlr_scene_set_linux_dmabuf_v1(scene,
				wlr_linux_dmabuf_v1_create_with_renderer(dpy, 5, drw));
	}

	if ((drm_fd = wlr_renderer_get_drm_fd(drw)) >= 0 && drw->features.timeline
			&& backend->features.timeline)
		wlr_linux_drm_syncobj_manager_v1_create(dpy, 1, drm_fd);

	/* Autocreates an allocator for us.
	 * The allocator is the bridge between the renderer and the backend. It
	 * handles the buffer creation, allowing wlroots to render onto the
	 * screen */
	if (!(alloc = wlr_allocator_autocreate(backend, drw)))
		die("couldn't create allocator");

	/* This creates some hands-off wlroots interfaces. The compositor is
	 * necessary for clients to allocate surfaces and the data device manager
	 * handles the clipboard. Each of these wlroots interfaces has room for you
	 * to dig your fingers in and play with their behavior if you want. Note that
	 * the clients cannot set the selection directly without compositor approval,
	 * see the setsel() function. */
	compositor = wlr_compositor_create(dpy, 6, drw);
	wlr_subcompositor_create(dpy);
	wlr_data_device_manager_create(dpy);
	wlr_export_dmabuf_manager_v1_create(dpy);
	wlr_screencopy_manager_v1_create(dpy);
	wlr_data_control_manager_v1_create(dpy);
	wlr_ext_data_control_manager_v1_create(dpy, 1);
	wlr_primary_selection_v1_device_manager_create(dpy);
	wlr_viewporter_create(dpy);
	wlr_single_pixel_buffer_manager_v1_create(dpy);
	wlr_fractional_scale_manager_v1_create(dpy, 1);
	wlr_presentation_create(dpy, backend, 2);
	wlr_alpha_modifier_v1_create(dpy);

	/* Initializes the interface used to implement urgency hints */
	activation = wlr_xdg_activation_v1_create(dpy);
	wl_signal_add(&activation->events.request_activate, &request_activate);

	wlr_scene_set_gamma_control_manager_v1(scene, wlr_gamma_control_manager_v1_create(dpy));

	power_mgr = wlr_output_power_manager_v1_create(dpy);
	wl_signal_add(&power_mgr->events.set_mode, &output_power_mgr_set_mode);

	/* Creates an output layout, which is a wlroots utility for working with an
	 * arrangement of screens in a physical layout. */
	output_layout = wlr_output_layout_create(dpy);
	wl_signal_add(&output_layout->events.change, &layout_change);

	wlr_xdg_output_manager_v1_create(dpy, output_layout);

	/* Configure a listener to be notified when new outputs are available on the
	 * backend. */
	wl_list_init(&mons);
	wl_list_init(&savedstates);
	wl_signal_add(&backend->events.new_output, &new_output);

	/* Set up our client lists, the xdg-shell and the layer-shell. The xdg-shell is a
	 * Wayland protocol which is used for application windows. For more
	 * detail on shells, refer to the article:
	 *
	 * https://drewdevault.com/2018/07/29/Wayland-shells.html
	 */
	wl_list_init(&clients);
	wl_list_init(&fstack);
	/* zoom */
	wl_list_init(&popup_zoom_list);
	/* zoom end */

	xdg_shell = wlr_xdg_shell_create(dpy, 6);
	wl_signal_add(&xdg_shell->events.new_toplevel, &new_xdg_toplevel);
	wl_signal_add(&xdg_shell->events.new_popup, &new_xdg_popup);

	layer_shell = wlr_layer_shell_v1_create(dpy, 3);
	wl_signal_add(&layer_shell->events.new_surface, &new_layer_surface);

	idle_notifier = wlr_idle_notifier_v1_create(dpy);

	idle_inhibit_mgr = wlr_idle_inhibit_v1_create(dpy);
	wl_signal_add(&idle_inhibit_mgr->events.new_inhibitor, &new_idle_inhibitor);

	session_lock_mgr = wlr_session_lock_manager_v1_create(dpy);
	wl_signal_add(&session_lock_mgr->events.new_lock, &new_session_lock);
	locked_bg = wlr_scene_rect_create(layers[LyrBlock], sgeom.width, sgeom.height,
			(float [4]){0.1f, 0.1f, 0.1f, 1.0f});
	wlr_scene_node_set_enabled(&locked_bg->node, 0);

	/* Use decoration protocols to negotiate server-side decorations */
	wlr_server_decoration_manager_set_default_mode(
			wlr_server_decoration_manager_create(dpy),
			WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
	xdg_decoration_mgr = wlr_xdg_decoration_manager_v1_create(dpy);
	wl_signal_add(&xdg_decoration_mgr->events.new_toplevel_decoration, &new_xdg_decoration);

	pointer_constraints = wlr_pointer_constraints_v1_create(dpy);
	wl_signal_add(&pointer_constraints->events.new_constraint, &new_pointer_constraint);

	relative_pointer_mgr = wlr_relative_pointer_manager_v1_create(dpy);
  
  /* tablet-input */
  tablet_mgr = wlr_tablet_v2_create(dpy);
  /* tablet-input end */

	/*
	 * Creates a cursor, which is a wlroots utility for tracking the cursor
	 * image shown on screen.
	 */
	cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(cursor, output_layout);

	/* Creates an xcursor manager, another wlroots utility which loads up
	 * Xcursor themes to source cursor images from and makes sure that cursor
	 * images are available at all scale factors on the screen (necessary for
	 * HiDPI support). Scaled cursors will be loaded with each output. */
	cursor_remember();
	cursor_mgr = wlr_xcursor_manager_create(cursor_cur_theme, cursor_cur_size);

	/*
	 * wlr_cursor *only* displays an image on screen. It does not move around
	 * when the pointer moves. However, we can attach input devices to it, and
	 * it will generate aggregate events for all of them. In these events, we
	 * can choose how we want to process them, forwarding them to clients and
	 * moving the cursor around. More detail on this process is described in
	 * https://drewdevault.com/2018/07/17/Input-handling-in-wlroots.html
	 *
	 * And more comments are sprinkled throughout the notify functions above.
	 */
	wl_signal_add(&cursor->events.motion, &cursor_motion);
	wl_signal_add(&cursor->events.motion_absolute, &cursor_motion_absolute);
	wl_signal_add(&cursor->events.button, &cursor_button);
	wl_signal_add(&cursor->events.axis, &cursor_axis);
	wl_signal_add(&cursor->events.frame, &cursor_frame);

	pointer_gestures = wlr_pointer_gestures_v1_create(dpy);
	wl_signal_add(&cursor->events.swipe_begin, &cursor_swipe_begin);
	wl_signal_add(&cursor->events.swipe_update, &cursor_swipe_update);
	wl_signal_add(&cursor->events.swipe_end, &cursor_swipe_end);
	wl_signal_add(&cursor->events.pinch_begin, &cursor_pinch_begin);
	wl_signal_add(&cursor->events.pinch_update, &cursor_pinch_update);
	wl_signal_add(&cursor->events.pinch_end, &cursor_pinch_end);
  
  /* tablet-input */
  wl_signal_add(&cursor->events.tablet_tool_proximity, &tablet_tool_proximity);
	wl_signal_add(&cursor->events.tablet_tool_axis, &tablet_tool_axis);
	wl_signal_add(&cursor->events.tablet_tool_button, &tablet_tool_button);
	wl_signal_add(&cursor->events.tablet_tool_tip, &tablet_tool_tip);
  /* tablet-input end */

	cursor_shape_mgr = wlr_cursor_shape_manager_v1_create(dpy, 1);
	wl_signal_add(&cursor_shape_mgr->events.request_set_shape, &request_set_cursor_shape);

	/*
	 * Configures a seat, which is a single "seat" at which a user sits and
	 * operates the computer. This conceptually includes up to one keyboard,
	 * pointer, touch, and drawing tablet device. We also rig up a listener to
	 * let us know when new input devices are available on the backend.
	 */
	wl_signal_add(&backend->events.new_input, &new_input_device);
	virtual_keyboard_mgr = wlr_virtual_keyboard_manager_v1_create(dpy);
	wl_signal_add(&virtual_keyboard_mgr->events.new_virtual_keyboard,
			&new_virtual_keyboard);
	virtual_pointer_mgr = wlr_virtual_pointer_manager_v1_create(dpy);
	wl_signal_add(&virtual_pointer_mgr->events.new_virtual_pointer,
			&new_virtual_pointer);

	seat = wlr_seat_create(dpy, "seat0");
	wl_signal_add(&seat->events.request_set_cursor, &request_cursor);
	wl_signal_add(&seat->events.request_set_selection, &request_set_sel);
	wl_signal_add(&seat->events.request_set_primary_selection, &request_set_psel);
	wl_signal_add(&seat->events.request_start_drag, &request_start_drag);
	wl_signal_add(&seat->events.start_drag, &start_drag);

	kb_group = createkeyboardgroup();
	wl_list_init(&kb_group->destroy.link);

	output_mgr = wlr_output_manager_v1_create(dpy);
	wl_signal_add(&output_mgr->events.apply, &output_mgr_apply);
	wl_signal_add(&output_mgr->events.test, &output_mgr_test);

	/* Make sure XWayland clients don't connect to the parent X server,
	 * e.g when running in the x11 backend or the wayland backend and the
	 * compositor has Xwayland support */
	unsetenv("DISPLAY");
#ifdef XWAYLAND
	/*
	 * Initialise the XWayland X server.
	 * It will be started when the first X client is started.
	 */
	if ((xwayland = wlr_xwayland_create(dpy, compositor, 1))) {
		wl_signal_add(&xwayland->events.ready, &xwayland_ready);
		wl_signal_add(&xwayland->events.new_surface, &new_xwayland_surface);

		setenv("DISPLAY", xwayland->display_name, 1);
	} else {
		fprintf(stderr, "failed to setup XWayland X server, continuing without it\n");
	}
#endif
}

void
spawn(const Arg *arg)
{
	pid_t pid;

	/* rule: a new window cannot be opened while the first one is still
	 * waiting for its size to be selected */
	if (waiting_geo_client)
		return;
	/* ...nor while the previously spawned program has not shown its window
	 * yet.  The lock is released on map, when the child exits (kill() fails
	 * once SIGCHLD has reaped it) or after SPAWN_LOCK_TIMEOUT_MS, so a
	 * program that never opens a window cannot block spawning forever. */
	if (spawn_lock_pid > 0) {
		if (kill(spawn_lock_pid, 0) == 0 &&
				eve_monotonic_ms() - spawn_lock_start_ms < SPAWN_LOCK_TIMEOUT_MS)
			return;
		spawn_lock_pid = 0;
	}

	if ((pid = fork()) > 0) {
		spawn_lock_pid = pid;
		spawn_lock_start_ms = eve_monotonic_ms();
		return;
	}
	if (pid == 0) {
		dup2(STDERR_FILENO, STDOUT_FILENO);
		setsid();
		execvp(((char **)arg->v)[0], (char **)arg->v);
		die("eve: execvp %s failed:", ((char **)arg->v)[0]);
	}
}

void
startdrag(struct wl_listener *listener, void *data)
{
	struct wlr_drag *drag = data;
	if (!drag->icon)
		return;

	drag->icon->data = &wlr_scene_drag_icon_create(drag_icon, drag->icon)->node;
	LISTEN_STATIC(&drag->icon->events.destroy, destroydragicon);
}

void
tag(const Arg *arg)
{
	Client *sel = focustop(selmon);
	if (!sel || (arg->ui & TAGMASK) == 0)
		return;

	sel->tags = arg->ui & TAGMASK;
	/* infinite_canvas */
	if (selmon) {
		unsigned int _i;
		for (_i = 0; _i < TAGCOUNT; _i++) {
			if (arg->ui & (1u << _i)) {
				sel->saved_cx = selmon->canvas[_i].cx + (selmon->w.width  - sel->geom.width)  / 2;
				sel->saved_cy = selmon->canvas[_i].cy + (selmon->w.height - sel->geom.height) / 2;
				sel->saved_cw = sel->geom.width;
				sel->saved_ch = sel->geom.height;
				sel->was_on_canvas = 1;
				break;
			}
		}
	}
	/* infinite_canvas_end */
	focusclient(focustop(selmon), 1);
	arrange(selmon);
	printstatus();
}

void
tagmon(const Arg *arg)
{
	Client *sel = focustop(selmon);
	if (sel)
		setmon(sel, dirtomon(arg->i), 0);
}

#ifndef MAGNET_SNAP_DIST
#define MAGNET_SNAP_DIST 12 /* on-screen pixels within which a dragged window's edge magnetically aligns to another edge */
#endif

/* Adjusts a candidate drag position (*nx, *ny) so that if any edge of the
 * dragged window c is within MAGNET_SNAP_DIST screen-pixels of an edge of
 * another visible window (or the monitor's own usable area), it snaps
 * flush against it -- GNOME/driftwm style magnetic edge alignment. Unlike
 * trysnap(), this never resizes the window or forces it into a half/quarter
 * region; it only nudges position, and only when actually close to an edge. */
#ifndef ALIGN_SNAP_DIST
#define ALIGN_SNAP_DIST 60 /* on-screen pixels: how much top/bottom mismatch still counts as "close enough" to auto-align when snapping side-by-side against a window */
#endif

static void
snap_edges(Client *c, Monitor *m, int *nx, int *ny)
{
	Client *o, *xpartner = NULL;
	struct wlr_box cand;
	int best_dx = 0, best_dy = 0, have_dx = 0, have_dy = 0;
	int thresh, align_tol;
	/* space left between two windows that snap edge-to-edge (SNAP_GAP in
	 * config.lua, read on every call so it can be changed at runtime) */
	int gap = SNAP_GAP > 0 ? SNAP_GAP : 0;

	if (!c || !m)
		return;

	thresh = MAGNET_SNAP_DIST;
	if (m->zoom_scale > 1e-9)
		thresh = (int)llround(MAGNET_SNAP_DIST / m->zoom_scale);
	align_tol = ALIGN_SNAP_DIST;
	if (m->zoom_scale > 1e-9)
		align_tol = (int)llround(ALIGN_SNAP_DIST / m->zoom_scale);

	cand.x = *nx;
	cand.y = *ny;
	cand.width = c->geom.width;
	cand.height = c->geom.height;

	/* Snap against the monitor's own usable-area edges. */
	{
		struct wlr_box *w = &m->w;
		int d;
		d = abs(cand.x - w->x);
		if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = w->x - cand.x; have_dx = 1; }
		d = abs((cand.x + cand.width) - (w->x + w->width));
		if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = (w->x + w->width) - (cand.x + cand.width); have_dx = 1; }
		d = abs(cand.y - w->y);
		if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = w->y - cand.y; have_dy = 1; }
		d = abs((cand.y + cand.height) - (w->y + w->height));
		if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = (w->y + w->height) - (cand.y + cand.height); have_dy = 1; }
	}

	/* Snap against every other visible window's edges, at whatever
	 * size each window actually is -- no resizing involved. */
	wl_list_for_each(o, &clients, link) {
		int d;
		if (o == c || !VISIBLEON(o, m))
			continue;

		/* Only snap horizontally if the two windows vertically overlap
		 * (and vice versa) -- otherwise aligning to a window nowhere
		 * near it vertically would look wrong, not like a real snap. */
		if (cand.y < o->geom.y + o->geom.height && o->geom.y < cand.y + cand.height) {
			d = abs(cand.x - o->geom.x);
			if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = o->geom.x - cand.x; have_dx = 1; xpartner = o; }
			d = abs(cand.x - (o->geom.x + o->geom.width + gap));
			if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = (o->geom.x + o->geom.width + gap) - cand.x; have_dx = 1; xpartner = o; }
			d = abs((cand.x + cand.width) - (o->geom.x + o->geom.width));
			if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = (o->geom.x + o->geom.width) - (cand.x + cand.width); have_dx = 1; xpartner = o; }
			d = abs((cand.x + cand.width) - (o->geom.x - gap));
			if (d <= thresh && (!have_dx || d < abs(best_dx))) { best_dx = (o->geom.x - gap) - (cand.x + cand.width); have_dx = 1; xpartner = o; }
		}

		if (cand.x < o->geom.x + o->geom.width && o->geom.x < cand.x + cand.width) {
			d = abs(cand.y - o->geom.y);
			if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = o->geom.y - cand.y; have_dy = 1; }
			d = abs(cand.y - (o->geom.y + o->geom.height + gap));
			if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = (o->geom.y + o->geom.height + gap) - cand.y; have_dy = 1; }
			d = abs((cand.y + cand.height) - (o->geom.y + o->geom.height));
			if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = (o->geom.y + o->geom.height) - (cand.y + cand.height); have_dy = 1; }
			d = abs((cand.y + cand.height) - (o->geom.y - gap));
			if (d <= thresh && (!have_dy || d < abs(best_dy))) { best_dy = (o->geom.y - gap) - (cand.y + cand.height); have_dy = 1; }
		}
	}

	/* Compound alignment: if we're snapping side-by-side against a
	 * specific window (xpartner) and didn't already find a tight,
	 * independent Y-edge snap, check whether that partner's top or
	 * bottom edge is within a moderate tolerance -- close enough that
	 * it looks like it was "meant" to line up (a bit higher/lower is
	 * fine). If the mismatch is large (genuinely far apart vertically,
	 * not just a small offset), leave the vertical position untouched. */
	if (have_dx && xpartner && !have_dy) {
		int top_d = abs(cand.y - xpartner->geom.y);
		int bot_d = abs((cand.y + cand.height) - (xpartner->geom.y + xpartner->geom.height));
		if (top_d <= align_tol || bot_d <= align_tol) {
			if (top_d <= bot_d)
				best_dy = xpartner->geom.y - cand.y;
			else
				best_dy = (xpartner->geom.y + xpartner->geom.height) - (cand.y + cand.height);
			have_dy = 1;
		}
	}

	/* Sticky snap: once stuck, the window stays at the snapped position until
	 * the pointer has moved snaprelease screen pixels away from it. */
	{
		int rel = (int)llround(config.snaprelease);
		int rawx = *nx, rawy = *ny;

		if (m->zoom_scale > 1e-9)
			rel = (int)llround(config.snaprelease / m->zoom_scale);
		if (rel < thresh)
			rel = thresh;

		if (snap_stuck_x && abs(rawx - snap_pos_x) <= rel)
			*nx = snap_pos_x;
		else if (have_dx) {
			*nx = rawx + best_dx;
			snap_stuck_x = 1;
			snap_pos_x = *nx;
		} else
			snap_stuck_x = 0;

		if (snap_stuck_y && abs(rawy - snap_pos_y) <= rel)
			*ny = snap_pos_y;
		else if (have_dy) {
			*ny = rawy + best_dy;
			snap_stuck_y = 1;
			snap_pos_y = *ny;
		} else
			snap_stuck_y = 0;
	}
}

#ifndef RESIZE_MAGNET_SNAP_DIST
#define RESIZE_MAGNET_SNAP_DIST 48
#endif
#ifndef RESIZE_MAGNET_RELEASE_DIST
#define RESIZE_MAGNET_RELEASE_DIST 80
#endif

/* When a floating window is already magnetically touching another window,
 * resizing its lower/right edge acts like a shared divider.  Near the
 * balanced size, the divider becomes sticky and snaps to the exact
 * half-way point of the two-window cluster. */
static void
resize_magnetically(Client *c, Monitor *m, struct wlr_box *geo)
{
	Client *o, *right = NULL, *below = NULL;
	int minw, minh, thresh, release;
	int right_edge, bottom_edge;
	int xdist = 0x3fffffff, ydist = 0x3fffffff;
	int cluster_left, cluster_right, cluster_top, cluster_bottom;
	int balance_x, balance_y;
	int proposed_x, proposed_y;
	int sgap = SNAP_GAP > 0 ? SNAP_GAP : 0; /* configured gap between snapped windows */

	if (!c || !m || !geo)
		return;

	thresh = RESIZE_MAGNET_SNAP_DIST;
	release = RESIZE_MAGNET_RELEASE_DIST;
	if (m->zoom_scale > 1e-9) {
		thresh = (int)llround((double)RESIZE_MAGNET_SNAP_DIST / m->zoom_scale);
		release = (int)llround((double)RESIZE_MAGNET_RELEASE_DIST / m->zoom_scale);
	}

	minw = 1 + 2 * (int)c->bw;
	minh = 1 + 2 * (int)c->bw + (int)c->th;

	/* Find a window magnetically attached to the moving right edge. */
	wl_list_for_each(o, &clients, link) {
		int gap, overlap;
		if (o == c || o->mon != m || !VISIBLEON(o, m) || o->isfullscreen)
			continue;

		overlap = MIN(c->geom.y + c->geom.height, o->geom.y + o->geom.height)
			- MAX(c->geom.y, o->geom.y);
		if (overlap <= 0)
			continue;

		gap = abs((c->geom.x + c->geom.width + sgap) - o->geom.x);
		if (gap <= MAGNET_SNAP_DIST && o->geom.x >= c->geom.x + minw
				&& gap < xdist) {
			right = o;
			xdist = gap;
		}
	}

	/* Find a window magnetically attached to the moving bottom edge. */
	wl_list_for_each(o, &clients, link) {
		int gap, overlap;
		if (o == c || o->mon != m || !VISIBLEON(o, m) || o->isfullscreen)
			continue;

		overlap = MIN(c->geom.x + c->geom.width, o->geom.x + o->geom.width)
			- MAX(c->geom.x, o->geom.x);
		if (overlap <= 0)
			continue;

		gap = abs((c->geom.y + c->geom.height + sgap) - o->geom.y);
		if (gap <= MAGNET_SNAP_DIST && o->geom.y >= c->geom.y + minh
				&& gap < ydist) {
			below = o;
			ydist = gap;
		}
	}

	/* Horizontal cluster: c | right
	 * Keep the shared divider intact and snap it to the exact 50/50 point
	 * when the two widths are close enough. */
	if (right && (resize_edges & RE_R)) {
		right_edge = geo->x + geo->width;
		cluster_left = c->geom.x;
		cluster_right = right->geom.x + right->geom.width;
		/* c | gap | right: equal widths leave the gap in the middle */
		balance_x = cluster_left + (cluster_right - cluster_left - sgap) / 2;
		proposed_x = right_edge;

		if (resize_snap_x_target) {
			if (abs(proposed_x - resize_snap_x_target) <= release) {
				proposed_x = resize_snap_x_target;
			} else {
				resize_snap_x_target = 0;
			}
		}

		if (!resize_snap_x_target &&
				abs((proposed_x - cluster_left) - right->geom.width) <= thresh) {
			resize_snap_x_target = balance_x;
			proposed_x = balance_x;
		}

		/* Respect minimum sizes on both sides. */
		proposed_x = MAX(cluster_left + minw, proposed_x);
		proposed_x = MIN(cluster_right - sgap - (1 + 2 * (int)right->bw), proposed_x);

		if (resize_snap_x_target)
			resize_snap_x_target = proposed_x;

		geo->width = MAX(minw, proposed_x - c->geom.x);

		/* Resize the partner so the magnetic connection stays intact. */
		{
			struct wlr_box other = right->geom;
			other.x = proposed_x + sgap;
			other.width = cluster_right - proposed_x - sgap;
			if (other.width >= 1 + 2 * (int)right->bw)
				resize_follow(right, other);
		}
	} else {
		resize_snap_x_target = 0;
	}

	/* Vertical cluster: c
	 *                  ---
	 *                  below
	 *
	 * Same sticky 50/50 divider behavior for the bottom edge. */
	if (below && (resize_edges & RE_B)) {
		bottom_edge = geo->y + geo->height;
		cluster_top = c->geom.y;
		cluster_bottom = below->geom.y + below->geom.height;
		balance_y = cluster_top + (cluster_bottom - cluster_top - sgap) / 2;
		proposed_y = bottom_edge;

		if (resize_snap_y_target) {
			if (abs(proposed_y - resize_snap_y_target) <= release) {
				proposed_y = resize_snap_y_target;
			} else {
				resize_snap_y_target = 0;
			}
		}

		if (!resize_snap_y_target &&
				abs((proposed_y - cluster_top) - below->geom.height) <= thresh) {
			resize_snap_y_target = balance_y;
			proposed_y = balance_y;
		}

		proposed_y = MAX(cluster_top + minh, proposed_y);
		proposed_y = MIN(cluster_bottom - sgap - (1 + 2 * (int)below->bw + (int)below->th), proposed_y);

		if (resize_snap_y_target)
			resize_snap_y_target = proposed_y;

		geo->height = MAX(minh, proposed_y - c->geom.y);

		/* Resize the partner so the magnetic connection stays intact. */
		{
			struct wlr_box other = below->geom;
			other.y = proposed_y + sgap;
			other.height = cluster_bottom - proposed_y - sgap;
			if (other.height >= 1 + 2 * (int)below->bw + (int)below->th)
				resize_follow(below, other);
		}
	} else {
		resize_snap_y_target = 0;
	}
}


void
togglefullscreen(const Arg *arg)
{
	Client *sel = focustop(selmon);
	if (sel)
		setfullscreen(sel, !sel->isfullscreen);
}

void
togglefakefullscreen(const Arg *arg)
{
	Client *c = focustop(selmon);

	if (!c || !c->mon || c->isfullscreen)
		return; /* real fullscreen already owns the screen; don't fight it */

	if (!c->isfakefullscreen) {
		/* Fake fullscreen covers the whole usable monitor, but keeps loom's
		 * normal double border visible. Remember the old geometry first so the
		 * exact window position and size can be restored when toggled off. */
		c->prev = c->geom;
		c->isfakefullscreen = 1;

		client_apply_decoration(c, 1);
		resize(c, c->mon->m, 0);
	} else {
		c->isfakefullscreen = 0;
		client_apply_decoration(c, 1);
		resize(c, c->prev, 0);
	}
	arrange(c->mon);
	printstatus();
}

/* labwc-style directional snap state machine.
 *
 * The 8 snap states are:
 *
 *        TL   T   TR
 *         L   F    R
 *        BL   B   BR
 *
 * Directional keys move between adjacent states along the corresponding
 * axis.  F is the bridge between opposite full-height/full-width states.
 */
void
snaptoposition(const Arg *arg)
{
	Client *c = focustop(selmon);
	struct wlr_box *w;
	struct wlr_box left, right, top, bottom;
	struct wlr_box tl, tr, bl, br;
	struct wlr_box box, cur;
	int state = -1;
	int halfw, halfh, rightw, bottomh;

	if (!c || !c->mon || c->isfullscreen || c->isfakefullscreen)
		return;

	w = &c->mon->w;

	halfw = w->width / 2;
	halfh = w->height / 2;
	rightw = w->width - halfw;
	bottomh = w->height - halfh;

	left   = (struct wlr_box){w->x, w->y, halfw, w->height};
	right  = (struct wlr_box){w->x + halfw, w->y, rightw, w->height};
	top    = (struct wlr_box){w->x, w->y, w->width, halfh};
	bottom = (struct wlr_box){w->x, w->y + halfh, w->width, bottomh};
	tl     = (struct wlr_box){w->x, w->y, halfw, halfh};
	tr     = (struct wlr_box){w->x + halfw, w->y, rightw, halfh};
	bl     = (struct wlr_box){w->x, w->y + halfh, halfw, bottomh};
	br     = (struct wlr_box){w->x + halfw, w->y + halfh, rightw, bottomh};

	cur = c->geom;

	/* c->geom stores the exact snap box, including the compositor border.
	 * Use exact geometry matching here: >= would let a larger side or full-screen
	 * box also match a corner state and break the directional state machine. */
	if (cur.x == tl.x && cur.y == tl.y &&
			cur.width == tl.width &&
			cur.height == tl.height)
		state = 1; /* top-left */
	else if (cur.x == top.x && cur.y == top.y &&
			cur.width == top.width &&
			cur.height == top.height)
		state = 2; /* top */
	else if (cur.x == tr.x && cur.y == tr.y &&
			cur.width == tr.width &&
			cur.height == tr.height)
		state = 3; /* top-right */
	else if (cur.x == right.x && cur.y == right.y &&
			cur.width == right.width &&
			cur.height == right.height)
		state = 4; /* right */
	else if (cur.x == br.x && cur.y == br.y &&
			cur.width == br.width &&
			cur.height == br.height)
		state = 5; /* bottom-right */
	else if (cur.x == bottom.x && cur.y == bottom.y &&
			cur.width == bottom.width &&
			cur.height == bottom.height)
		state = 6; /* bottom */
	else if (cur.x == bl.x && cur.y == bl.y &&
			cur.width == bl.width &&
			cur.height == bl.height)
		state = 7; /* bottom-left */
	else if (cur.x == left.x && cur.y == left.y &&
			cur.width == left.width &&
			cur.height == left.height)
		state = 0; /* left */
	else if (cur.x == w->x && cur.y == w->y &&
			cur.width == w->width &&
			cur.height == w->height)
		state = 8; /* fake/fullscreen snap bridge */

	/* Unknown geometry: a directional key simply snaps into its requested
	 * destination rather than trying to infer a previous state. */
	if (state < 0) {
		switch (arg->i) {
		case SnapLeft:        box = left; break;
		case SnapRight:       box = right; break;
		case SnapTop:         box = top; break;
		case SnapBottom:      box = bottom; break;
		case SnapTopLeft:     box = tl; break;
		case SnapTopRight:    box = tr; break;
		case SnapBottomLeft:  box = bl; break;
		case SnapBottomRight: box = br; break;
		default: return;
		}
		resize(c, box, 0);
		return;
	}

	/* Explicit directional state graph.  This keeps every edge deterministic
	 * and avoids the old fullscreen/corner fall-through bugs. */
	switch (arg->i) {
	case SnapLeft:
		switch (state) {
		case 2: box = tl; break; /* T  -> TL */
		case 3: box = top; break; /* TR -> T */
		case 4: box = *w; break;
		case 5: box = bottom; break; /* BR -> B */
		case 6: box = bl; break; /* B  -> BL */
		case 7: box = br; break; /* BL -> BR */
		case 8: box = left; break; /* F  -> L */
		default: return;
		}
		break;

	case SnapRight:
		switch (state) {
		case 0: box = *w; break; /* L  -> F */
		case 1: box = top; break; /* TL -> T */
		case 2: box = tr; break; /* T  -> TR */
		case 5: box = bl; break; /* BR -> BL */
		case 6: box = br; break; /* B  -> BR */
		case 7: box = bottom; break; /* BL -> B */
		case 8: box = right; break; /* F  -> R */
		default: return;
		}
		break;

	case SnapTop:
		switch (state) {
		case 0: box = tl; break; /* L  -> TL */
		case 1: box = top; break; /* TL -> T */
		case 3: box = top; break; /* TR -> T */
		case 4: box = tr; break; /* R  -> TR */
		case 5: box = right; break; /* BR -> R */
		case 6: box = *w; break; /* B  -> F */
		case 7: box = left; break; /* BL -> L */
		case 8: box = top; break; /* F  -> T */
		default: return;
		}
		break;

	case SnapBottom:
		switch (state) {
		case 0: box = bl; break; /* L  -> BL */
		case 1: box = left; break; /* TL -> L */
		case 2: box = *w; break; /* T  -> F */
		case 3: box = right; break; /* TR -> R */
		case 4: box = br; break; /* R  -> BR */
		case 5: box = right; break; /* BR -> R */
		case 7: box = bottom; break; /* BL -> B */
		case 8: box = bottom; break; /* F  -> B */
		default: return;
		}
		break;

	case SnapTopLeft:     box = tl; break;
	case SnapTopRight:    box = tr; break;
	case SnapBottomLeft:  box = bl; break;
	case SnapBottomRight: box = br; break;
	default: return;
	}

	resize(c, box, 0);
}

void
toggletag(const Arg *arg)
{
	uint32_t newtags;
	Client *sel = focustop(selmon);
	if (!sel || !(newtags = sel->tags ^ (arg->ui & TAGMASK)))
		return;

	sel->tags = newtags;
	focusclient(focustop(selmon), 1);
	arrange(selmon);
	printstatus();
}

void
toggleview(const Arg *arg)
{
	uint32_t newtagset;
	if (!(newtagset = selmon ? selmon->tagset[selmon->seltags] ^ (arg->ui & TAGMASK) : 0))
		return;

	selmon->tagset[selmon->seltags] = newtagset;
	focusclient(focustop(selmon), 1);
	arrange(selmon);
	printstatus();
}

void
unlocksession(struct wl_listener *listener, void *data)
{
	SessionLock *lock = wl_container_of(listener, lock, unlock);
	destroylock(lock, 1);
}

void
unmaplayersurfacenotify(struct wl_listener *listener, void *data)
{
	LayerSurface *l = wl_container_of(listener, l, unmap);

	l->mapped = 0;
	wlr_scene_node_set_enabled(&l->scene->node, 0);
	if (l == exclusive_focus)
		exclusive_focus = NULL;
	if (l->layer_surface->output && (l->mon = l->layer_surface->output->data))
		arrangelayers(l->mon);
	if (l->layer_surface->surface == seat->keyboard_state.focused_surface)
		focusclient(focustop(selmon), 1);
	motionnotify(0, NULL, 0, 0, 0, 0);
}

void
unmapnotify(struct wl_listener *listener, void *data)
{
	/* Called when the surface is unmapped, and should no longer be shown. */
	Client *c = wl_container_of(listener, c, unmap);
	if (c == grabc) {
		cursor_mode = CurNormal;
		grabc = NULL;
	}

	/* animation: leave a shrinking ghost behind (before the scene goes) */
	start_close_animation(c);
	/* animation end */

	if (client_is_unmanaged(c)) {
		if (c == exclusive_focus) {
			exclusive_focus = NULL;
			focusclient(focustop(selmon), 1);
		}
	} else {
		wl_list_remove(&c->link);
		setmon(c, NULL, 0);
		wl_list_remove(&c->flink);
	}
  
  if (c == waiting_geo_client) {
    waiting_geo_client = NULL;
    /* the window waiting for its region is gone: drop the prompt so it
     * cannot leave spawnregion_active stuck and block the menu forever */
    if (spawnregion_active || cursor_mode == CurSpawnRegion)
      spawnregion_cancel();
  }
	if (c == killpick_hover)
		killpick_hover = NULL;
	if (c == focus_hold)
		focus_hold = NULL;
	if (c == openanim_client) {
		openanim_client = NULL;
		openanim_running = 0;
	}
	c->dragging = 0;
	c->rs_active = 0;

	c->title_bg = NULL;
	c->title_tab_px = c->title_tab_h = c->title_tab_world = 0;
	memset(c->title_tab_border, 0, sizeof(c->title_tab_border));
	c->title_text = NULL;
	c->title_right = NULL;
	wlr_scene_node_destroy(&c->scene->node);
	printstatus();
	motionnotify(0, NULL, 0, 0, 0, 0);
}

void
updatemons(struct wl_listener *listener, void *data)
{
	/*
	 * Called whenever the output layout changes: adding or removing a
	 * monitor, changing an output's mode or position, etc. This is where
	 * the change officially happens and we update geometry, window
	 * positions, focus, and the stored configuration in wlroots'
	 * output-manager implementation.
	 */
	struct wlr_output_configuration_v1 *oconfig
			= wlr_output_configuration_v1_create();
	Client *c;
	struct wlr_output_configuration_head_v1 *config_head;
	Monitor *m;

	/* First remove from the layout the disabled monitors */
	wl_list_for_each(m, &mons, link) {
		if (m->wlr_output->enabled || m->asleep)
			continue;
		config_head = wlr_output_configuration_head_v1_create(oconfig, m->wlr_output);
		config_head->state.enabled = 0;
		/* Remove this output from the layout to avoid cursor enter inside it */
		wlr_output_layout_remove(output_layout, m->wlr_output);
		closemon(m);
		m->m = m->w = (struct wlr_box){0};
	}
	/* Insert outputs that need to */
	wl_list_for_each(m, &mons, link) {
		if (m->wlr_output->enabled
				&& !wlr_output_layout_get(output_layout, m->wlr_output))
			wlr_output_layout_add_auto(output_layout, m->wlr_output);
	}

	/* Now that we update the output layout we can get its box */
	wlr_output_layout_get_box(output_layout, NULL, &sgeom);

	wlr_scene_node_set_position(&root_bg->node, sgeom.x, sgeom.y);
	wlr_scene_rect_set_size(root_bg, sgeom.width, sgeom.height);

	/* Make sure the clients are hidden when loom is locked */
	wlr_scene_node_set_position(&locked_bg->node, sgeom.x, sgeom.y);
	wlr_scene_rect_set_size(locked_bg, sgeom.width, sgeom.height);

	wl_list_for_each(m, &mons, link) {
		if (!m->wlr_output->enabled)
			continue;
		config_head = wlr_output_configuration_head_v1_create(oconfig, m->wlr_output);

		/* Get the effective monitor geometry to use for surfaces */
		wlr_output_layout_get_box(output_layout, m->wlr_output, &m->m);
		m->w = m->m;
		wlr_scene_output_set_position(m->scene_output, m->m.x, m->m.y);

		wlr_scene_node_set_position(&m->fullscreen_bg->node, m->m.x, m->m.y);
		wlr_scene_rect_set_size(m->fullscreen_bg, m->m.width, m->m.height);

		if (m->lock_surface) {
			struct wlr_scene_tree *scene_tree = m->lock_surface->surface->data;
			wlr_scene_node_set_position(&scene_tree->node, m->m.x, m->m.y);
			wlr_session_lock_surface_v1_configure(m->lock_surface, m->m.width, m->m.height);
		}

		/* Calculate the effective monitor geometry to use for clients */
		arrangelayers(m);
		/* Don't move clients to the left output when plugging monitors */
		arrange(m);
		/* make sure fullscreen clients have the right size */
		if ((c = focustop(m)) && c->isfullscreen)
			resize(c, m->m, 0);

		/* Try to re-set the gamma LUT when updating monitors,
		 * it's only really needed when enabling a disabled output, but meh. */
		m->gamma_lut_changed = 1;

		config_head->state.x = m->m.x;
		config_head->state.y = m->m.y;

		if (!selmon) {
			selmon = m;
		}
	}

	if (selmon && selmon->wlr_output->enabled) {
		wl_list_for_each(c, &clients, link) {
			if (!c->mon && client_surface(c)->mapped)
				setmon(c, selmon, c->tags);
		}
		focusclient(focustop(selmon), 1);
		if (selmon->lock_surface) {
			client_notify_enter(selmon->lock_surface->surface,
					wlr_seat_get_keyboard(seat));
			client_activate_surface(selmon->lock_surface->surface, 1);
		}
	}

	/* FIXME: figure out why the cursor image is at 0,0 after turning all
	 * the monitors on.
	 * Move the cursor image where it used to be. It does not generate a
	 * wl_pointer.motion event for the clients, it's only the image what it's
	 * at the wrong position after all. */
	wlr_cursor_move(cursor, NULL, 0, 0);

	wlr_output_manager_v1_set_configuration(output_mgr, oconfig);
}

void
updatetitle(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_title);
	c->title_dirty = 1;
	if (c->title_bg && c->mon)
		zoom_update_scene_client(c);
	if (c == focustop(c->mon))
		printstatus();
}

void
urgent(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_activation_v1_request_activate_event *event = data;
	Client *c = NULL;
	toplevel_from_wlr_surface(event->surface, &c, NULL);
	if (!c || c == focustop(selmon))
		return;

	c->isurgent = 1;
	printstatus();

	if (client_surface(c)->mapped)
		client_set_state(c, TitleUrgent);
}

void
view(const Arg *arg)
{
	if (!selmon || (arg->ui & TAGMASK) == selmon->tagset[selmon->seltags])
		return;

	/* infinite_canvas */
	save_canvas_positions(selmon);
	/* infinite_canvas_end */

	selmon->seltags ^= 1; /* toggle sel tagset */
	if (arg->ui & TAGMASK)
		selmon->tagset[selmon->seltags] = arg->ui & TAGMASK;

	/* infinite_canvas */
	restore_canvas_positions(selmon);
	/* infinite_canvas_end */

	focusclient(focustop(selmon), 1);
	arrange(selmon);
	printstatus();
}

void
virtualkeyboard(struct wl_listener *listener, void *data)
{
	struct wlr_virtual_keyboard_v1 *kb = data;
	/* virtual keyboards shouldn't share keyboard group */
	KeyboardGroup *group = createkeyboardgroup();
	/* Set the keymap to match the group keymap */
	wlr_keyboard_set_keymap(&kb->keyboard, group->wlr_group->keyboard.keymap);
	LISTEN(&kb->keyboard.base.events.destroy, &group->destroy, destroykeyboardgroup);

	/* Add the new keyboard to the group */
	wlr_keyboard_group_add_keyboard(group->wlr_group, &kb->keyboard);
}

void
virtualpointer(struct wl_listener *listener, void *data)
{
	struct wlr_virtual_pointer_v1_new_pointer_event *event = data;
	struct wlr_input_device *device = &event->new_pointer->pointer.base;

	wlr_cursor_attach_input_device(cursor, device);
	if (event->suggested_output)
		wlr_cursor_map_input_to_output(cursor, device, event->suggested_output);
}

Monitor *
xytomon(double x, double y)
{
	struct wlr_output *o = wlr_output_layout_output_at(output_layout, x, y);
	return o ? o->data : NULL;
}

void
xytonode(double x, double y, struct wlr_surface **psurface,
		Client **pc, LayerSurface **pl, double *nx, double *ny)
{
	struct wlr_scene_node *node, *pnode;
	struct wlr_surface *surface = NULL;
	Client *c = NULL;
	LayerSurface *l = NULL;
	int layer;

	for (layer = NUM_LAYERS - 1; !surface && layer >= 0; layer--) {
		if (!(node = wlr_scene_node_at(&layers[layer]->node, x, y, nx, ny)))
			continue;

		if (node->type == WLR_SCENE_NODE_BUFFER) {
			/* not every scene buffer is a surface (e.g. titlebar text) */
			struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(
					wlr_scene_buffer_from_node(node));
			surface = ss ? ss->surface : NULL;
		}
		for (pnode = node; pnode && !c; pnode = &pnode->parent->node)
			c = pnode->data;
		if (c && c->type == LayerShell) {
			l = (LayerSurface *)c;
			c = NULL;
		}
		/* A tab is compositor decoration, not a surface behind it. */
		if (c && !surface && titlebar_tab_hit(c, x, y))
			break;
	}

	/* zoom */
	if (c && surface && !c->isfullscreen
			&& c->mon && fabs(c->mon->zoom_scale - 1.0) >= 1e-9 && nx && ny) {
		Monitor *m = c->mon;
		double s = m->zoom_scale;
		if (surface == client_surface(c)) {
			int scene_x = (int)llround((double)c->geom.x * s + m->zoom_pan_x);
			int scene_y = (int)llround((double)c->geom.y * s + m->zoom_pan_y);
			int bw_s    = MAX(1, (int)llround((double)c->bw * s));
			int th_s    = (int)llround((double)c->th * s);
			int gw_s    = (int)llround((double)c->geom.width  * s);
			int gh_s    = (int)llround((double)c->geom.height * s);
			int inner_w = MAX(1, gw_s - 2 * bw_s);
			int inner_h = MAX(1, gh_s - 2 * bw_s - th_s);
			double cw   = (double)MAX(1, c->geom.width  - 2 * (int)c->bw);
			double ch   = (double)MAX(1, c->geom.height - 2 * (int)c->bw - (int)c->th);
			double ox   = (double)(scene_x + bw_s);
			double oy   = (double)(scene_y + bw_s + th_s);
			*nx = (x - ox) * cw / (double)inner_w;
			*ny = (y - oy) * ch / (double)inner_h;
		} else {
			int abs_nx = 0, abs_ny = 0;
			if (node && wlr_scene_node_coords(node, &abs_nx, &abs_ny)) {
				double cw = (double)MAX(1, c->geom.width  - 2 * (int)c->bw);
				double ch = (double)MAX(1, c->geom.height - 2 * (int)c->bw - (int)c->th);
				int gw_s    = (int)llround((double)c->geom.width  * s);
				int gh_s    = (int)llround((double)c->geom.height * s);
				int bw_s    = MAX(1, (int)llround((double)c->bw * s));
				int th_s    = (int)llround((double)c->th * s);
				int inner_w = MAX(1, gw_s - 2 * bw_s);
				int inner_h = MAX(1, gh_s - 2 * bw_s - th_s);
				*nx = (x - abs_nx) * cw / (double)inner_w;
				*ny = (y - abs_ny) * ch / (double)inner_h;
			}
		}
	}
	/* zoom end */

	if (psurface) *psurface = surface;
	if (pc) *pc = c;
	if (pl) *pl = l;
}

#ifdef XWAYLAND
void
activatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, activate);

	/* Only "managed" windows can be activated */
	if (!client_is_unmanaged(c))
		wlr_xwayland_surface_activate(c->surface.xwayland, 1);
}

void
associatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, associate);

	LISTEN(&client_surface(c)->events.map, &c->map, mapnotify);
	LISTEN(&client_surface(c)->events.unmap, &c->unmap, unmapnotify);
}

void
configurex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, configure);
	struct wlr_xwayland_surface_configure_event *event = data;
	if (!client_surface(c) || !client_surface(c)->mapped) {
		wlr_xwayland_surface_configure(c->surface.xwayland,
				event->x, event->y, event->width, event->height);
		return;
	}
	if (client_is_unmanaged(c)) {
		wlr_scene_node_set_position(&c->scene->node, event->x, event->y);
		wlr_xwayland_surface_configure(c->surface.xwayland,
				event->x, event->y, event->width, event->height);
		return;
	}
	resize(c, (struct wlr_box){.x = event->x - c->bw,
			.y = event->y - c->bw - c->th, .width = event->width + c->bw * 2,
			.height = event->height + c->bw * 2 + c->th}, 0);
}

void
createnotifyx11(struct wl_listener *listener, void *data)
{
	struct wlr_xwayland_surface *xsurface = data;
	Client *c;

	/* Allocate a Client for this surface */
	c = xsurface->data = ecalloc(1, sizeof(*c));
	c->surface.xwayland = xsurface;
	c->type = X11;
	client_apply_decoration(c, !client_is_unmanaged(c));

	/* Listen to the various events it can emit */
	LISTEN(&xsurface->events.associate, &c->associate, associatex11);
	LISTEN(&xsurface->events.destroy, &c->destroy, destroynotify);
	LISTEN(&xsurface->events.dissociate, &c->dissociate, dissociatex11);
	LISTEN(&xsurface->events.request_activate, &c->activate, activatex11);
	LISTEN(&xsurface->events.request_configure, &c->configure, configurex11);
	LISTEN(&xsurface->events.request_fullscreen, &c->fullscreen, fullscreennotify);
	LISTEN(&xsurface->events.set_hints, &c->set_hints, sethints);
	LISTEN(&xsurface->events.set_title, &c->set_title, updatetitle);
}

void
dissociatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, dissociate);
	wl_list_remove(&c->map.link);
	wl_list_remove(&c->unmap.link);
}

void
sethints(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_hints);
	struct wlr_surface *surface = client_surface(c);
	if (c == focustop(selmon) || !c->surface.xwayland->hints)
		return;

	c->isurgent = xcb_icccm_wm_hints_get_urgency(c->surface.xwayland->hints);
	printstatus();

	if (c->isurgent && surface && surface->mapped)
		client_set_state(c, TitleUrgent);
}

void
xwaylandready(struct wl_listener *listener, void *data)
{
	struct wlr_xcursor *xcursor;

	/* assign the one and only seat */
	wlr_xwayland_set_seat(xwayland, seat);

	/* Set the default XWayland cursor to match the rest of loom. */
	if ((xcursor = wlr_xcursor_manager_get_xcursor(cursor_mgr, "default", 1)))
		wlr_xwayland_set_cursor(xwayland,
				wlr_xcursor_image_get_buffer(xcursor->images[0]),
				xcursor->images[0]->hotspot_x, xcursor->images[0]->hotspot_y);
}
#endif

/* infinite_canvas */

int
getcurrenttag(Monitor *m)
{
	unsigned int i;
	for (i = 0; i < (unsigned int)TAGCOUNT && !(m->tagset[m->seltags] & (1u << i)); i++);
	return i < (unsigned int)TAGCOUNT ? (int)i : 0;
}

void
canvas_move_window(Client *c, int x, int y)
{
	if (!c->mon || !client_surface(c)->mapped)
		return;

	c->geom.x = x;
	c->geom.y = y;

	/* zoom */
	zoom_update_scene_client(c);
	/* zoom end */
}

void
homecanvas(const Arg *arg)
{
	int tagidx, cx, cy;
	if (!selmon)
		return;

	tagidx = getcurrenttag(selmon);
	cx = selmon->canvas[tagidx].cx;
	cy = selmon->canvas[tagidx].cy;

	/* animation: same effect as the old instant shift by (-cx, -cy) */
	canvas_pan_request(selmon, -cx, -cy);
	/* animation end */
}

/* Instantly puts canvas point (0, 0) at the top-left corner of the current
 * monitor, at the current zoom -- the same "view" coordinates leelacoord
 * shows.  homecanvas() is the animated variant that only undoes the pan. */
void
teleportcanvas(const Arg *arg)
{
	Monitor *m = selmon;
	double s;
	int dx, dy, tagidx;

	if (!m || !m->canvas)
		return;

	anim_cancel(m);
	tagidx = getcurrenttag(m);
	s = m->zoom_scale > 0.0 ? m->zoom_scale : 1.0;
	/* view = (m.x - zoom_pan) / s - cx; shifting by d moves view by -d */
	dx = (int)llround((m->m.x - m->zoom_pan_x) / s - m->canvas[tagidx].cx);
	dy = (int)llround((m->m.y - m->zoom_pan_y) / s - m->canvas[tagidx].cy);
	if (dx == 0 && dy == 0)
		return;

	canvas_shift(m, dx, dy);
}

#ifndef MOVE_CANVAS_STEP
#define MOVE_CANVAS_STEP 120
#endif

void
movecanvas(const Arg *arg)
{
	Client *c;
	int tagidx, dx, dy;
	if (!selmon)
		return;

	tagidx = getcurrenttag(selmon);
	dx = 0;
	dy = 0;

	switch (arg->i) {
	case 0: dx = -MOVE_CANVAS_STEP; break;
	case 1: dx =  MOVE_CANVAS_STEP; break;
	case 2: dy = -MOVE_CANVAS_STEP; break;
	case 3: dy =  MOVE_CANVAS_STEP; break;
	}

	selmon->canvas[tagidx].cx -= dx;
	selmon->canvas[tagidx].cy -= dy;

	wl_list_for_each(c, &clients, link) {
		if (!VISIBLEON(c, selmon))
			continue;
		c->geom.x -= dx;
		c->geom.y -= dy;
	}
	/* zoom */
	zoom_apply(selmon);
	/* zoom end */
}

#ifndef WINMOVE_STEP_PX
#define WINMOVE_STEP_PX 5 /* pixels nudged per keypress -- niri-style Ctrl+Alt+Arrow */
#endif
#ifndef WINRESIZE_STEP_PX
#define WINRESIZE_STEP_PX 5 /* pixels resized per keypress -- niri-style Ctrl+Shift+Arrow */
#endif

/* Nudges the focused window by a fixed step in one direction (0=left,
 * 1=right, 2=up, 3=down -- same convention as movecanvas()). Forces the
 * window floating first, matching how interactive dragging already
 * behaves, so the bind has a visible effect regardless of current layout. */
void
movewinbykeys(const Arg *arg)
{
	Client *c = focustop(selmon);
	struct wlr_box geo;

	if (!c || !c->mon || c->isfullscreen || c->isfakefullscreen)
		return;

	geo = c->geom;
	switch (arg->i) {
	case 0: geo.x -= WINMOVE_STEP_PX; break; /* left */
	case 1: geo.x += WINMOVE_STEP_PX; break; /* right */
	case 2: geo.y -= WINMOVE_STEP_PX; break; /* up */
	case 3: geo.y += WINMOVE_STEP_PX; break; /* down */
	default: return;
	}
	resize(c, geo, 1);
}

/* Resizes the focused window by a fixed step (0=left, 1=right, 2=up,
 * 3=down). Follows the traditional i3/sway-style resize-mode convention:
 * left/right adjust width (left shrinks, right grows), up/down adjust
 * height (up shrinks, down grows) -- anchored at the window's current
 * top-left corner, so only the size changes, not the position. */
void
resizewinbykeys(const Arg *arg)
{
	Client *c = focustop(selmon);
	struct wlr_box geo;
	int minw, minh;

	if (!c || !c->mon || c->isfullscreen || c->isfakefullscreen)
		return;

	minw = 1 + 2 * (int)c->bw;
	minh = 1 + 2 * (int)c->bw + (int)c->th;
	geo = c->geom;
	switch (arg->i) {
	case 0: geo.width = MAX(minw, geo.width - WINRESIZE_STEP_PX); break; /* left: shrink width */
	case 1: geo.width += WINRESIZE_STEP_PX; break; /* right: grow width */
	case 2: geo.height = MAX(minh, geo.height - WINRESIZE_STEP_PX); break; /* up: shrink height */
	case 3: geo.height += WINRESIZE_STEP_PX; break; /* down: grow height */
	default: return;
	}
	resize(c, geo, 1);
}

void
movecanvasmouse(const Arg *arg)
{
	if (!selmon)
		return;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;

	canvas_pan_multiplier = arg ? arg->f : 1.0f;
	canvas_pan_accum_x = 0.0f;
	canvas_pan_accum_y = 0.0f;
	/* animation: grabbing the canvas stops any running pan/fling */
	anim_cancel(selmon);
	canvas_pan_cum_x = 0.0;
	canvas_pan_cum_y = 0.0;
	vtrack_reset();
	/* animation end */

	wlr_cursor_set_xcursor(cursor, cursor_mgr, "all-scroll");
	cursor_mode = CurMove;
	grabc = NULL;
	canvas_panning = 1;
	canvas_pan_last_x = cursor->x;
	canvas_pan_last_y = cursor->y;
}

void
save_canvas_positions(Monitor *m)
{
	Client *c;
	int tagidx = getcurrenttag(m);

	anim_cancel(m); /* animation */

	m->canvas[tagidx].saved_cx = m->canvas[tagidx].cx;
	m->canvas[tagidx].saved_cy = m->canvas[tagidx].cy;

	wl_list_for_each(c, &clients, link) {
		if (!VISIBLEON(c, m))
			continue;
		c->saved_cx = c->geom.x + m->canvas[tagidx].cx;
		c->saved_cy = c->geom.y + m->canvas[tagidx].cy;
		c->saved_cw = c->geom.width;
		c->saved_ch = c->geom.height;
		c->was_on_canvas = 1;
	}
}

void
restore_canvas_positions(Monitor *m)
{
	Client *c;
	int tagidx = getcurrenttag(m);

	anim_cancel(m); /* animation */

	m->canvas[tagidx].cx = m->canvas[tagidx].saved_cx;
	m->canvas[tagidx].cy = m->canvas[tagidx].saved_cy;

	wl_list_for_each(c, &clients, link) {
		int tx, ty;

		if (!VISIBLEON(c, m) || !c->was_on_canvas)
			continue;

		tx = c->saved_cx - m->canvas[tagidx].cx;
		ty = c->saved_cy - m->canvas[tagidx].cy;

		c->geom.width  = c->saved_cw;
		c->geom.height = c->saved_ch;

		c->geom.x = tx;
		c->geom.y = ty;

		/* zoom */
		zoom_update_scene_client(c);
		/* zoom end */

		c->resize = client_set_size(c,
			c->geom.width  - 2 * c->bw,
			c->geom.height - 2 * c->bw - c->th);
	}
}

void
centerwindow(const Arg *arg)
{
	Monitor *m;
	int screen_cx, screen_cy, win_cx, win_cy, dx, dy;
	Client *c = (arg && arg->v) ? (Client *)arg->v : focustop(selmon);

	if (!c || !c->mon)
		return;

	m = c->mon;

	screen_cx = m->w.x + m->w.width  / 2;
	screen_cy = m->w.y + m->w.height / 2;
	win_cx    = c->geom.x + c->geom.width  / 2;
	win_cy    = c->geom.y + c->geom.height / 2;

	dx = screen_cx - win_cx;
	dy = screen_cy - win_cy;

	if (dx == 0 && dy == 0)
		return;

	/* animation: glide to the target instead of jumping */
	canvas_pan_request(m, dx, dy);
	/* animation end */
}

void
bringintoview(Client *c)
{
	Monitor *m;
	int tagidx, dx, dy;
	struct wlr_box *w, *g;

	if (!c || !c->mon)
		return;

	m = c->mon;
	w = &m->w;
	g = &c->geom;

	/* Only skip teleportation when the target window is FULLY visible.
	 * A partially visible window must still trigger natural teleportation,
	 * even if a corner/edge of it is visible on the current canvas. This
	 * keeps focus and teleportation independent: fully visible nearby windows
	 * are simply focused, while any clipped/off-canvas window is brought to
	 * its own natural framing. */
	if (g->x >= w->x && g->y >= w->y &&
			g->x + g->width <= w->x + w->width &&
			g->y + g->height <= w->y + w->height)
		return; /* fully visible -- focus only, no teleport */

	tagidx = getcurrenttag(m);

	/* Each window remembers the pan (home_cx/home_cy) that was active
	 * when it was placed or last manually moved -- its own natural
	 * framing, independent of any other window's. Prefer restoring
	 * exactly that pan: no viewport clamping, no edges, no padding. */
	dx = c->home_cx - m->canvas[tagidx].cx;
	dy = c->home_cy - m->canvas[tagidx].cy;

	/* But if home-restore wouldn't actually reveal it (e.g. it was
	 * placed off-screen to begin with, so "home" is off-screen too),
	 * fall back to the minimal shift that brings its box into view. */
	if (g->x + dx < w->x || g->y + dy < w->y ||
			g->x + dx + g->width > w->x + w->width ||
			g->y + dy + g->height > w->y + w->height) {
		dx = 0;
		dy = 0;
		if (g->x < w->x)
			dx = w->x - g->x;
		else if (g->x + g->width > w->x + w->width)
			dx = (w->x + w->width) - (g->x + g->width);
		if (g->y < w->y)
			dy = w->y - g->y;
		else if (g->y + g->height > w->y + w->height)
			dy = (w->y + w->height) - (g->y + g->height);
	}

	if (dx == 0 && dy == 0)
		return; /* already framed exactly as it was */

	/* animation */
	canvas_pan_request(m, dx, dy);
	/* animation end */
}

/* infinite_canvas_end */

/* animation */

/* Cubic bezier easing, same "x1,y1,x2,y2" format as zoombezier. */
static double
bezier_ease(const char *spec, double t)
{
	double bx1 = 0.22, by1 = 1.0, bx2 = 0.36, by2 = 1.0;
	double cx, bx, ax, cy, by, ay, s;
	int i;

	if (spec)
		sscanf(spec, "%lf,%lf,%lf,%lf", &bx1, &by1, &bx2, &by2);
	if (t <= 0.0) return 0.0;
	if (t >= 1.0) return 1.0;

	cx = 3.0 * bx1;
	bx = 3.0 * (bx2 - bx1) - cx;
	ax = 1.0 - cx - bx;
	cy = 3.0 * by1;
	by = 3.0 * (by2 - by1) - cy;
	ay = 1.0 - cy - by;

	s = t;
	for (i = 0; i < 8; i++) {
		double xs  = ((ax * s + bx) * s + cx) * s;
		double dxs = (3.0 * ax * s + 2.0 * bx) * s + cx;
		if (fabs(dxs) < 1e-9) break;
		s -= (xs - t) / dxs;
		if (s < 0.0) s = 0.0;
		if (s > 1.0) s = 1.0;
	}
	return ((ay * s + by) * s + cy) * s;
}

/* ---- close animation --------------------------------------------------- */

/* A closed window is gone from the scene at unmap time, so a "ghost" -- a
 * frame-colored rect plus the window's last buffer -- shrinks in its place.
 * It lives in world coordinates and follows pans and zoom like a window. */
typedef struct {
	struct wl_list link;
	Monitor *mon;
	uint32_t tags;
	double wx, wy, ww, wh; /* world geometry, includes border */
	int gbw, gth, gtab;    /* border width, titlebar height, optional tab width */
	struct wlr_scene_tree *tree;
	struct wlr_scene_rect *bg, *tab;
	struct wlr_scene_buffer *buf;
	float col[4]; /* frame color, premultiplied; scaled by the fade */
	uint64_t start_ms;
} Ghost;

static struct wl_list ghosts;
static int ghosts_ready = 0;

static void
ghost_destroy(Ghost *g)
{
	wlr_scene_node_destroy(&g->tree->node); /* also drops the buffer lock */
	wl_list_remove(&g->link);
	free(g);
}

void
ghosts_drop(Monitor *m)
{
	Ghost *g, *tmp;

	if (!ghosts_ready)
		return;
	wl_list_for_each_safe(g, tmp, &ghosts, link) {
		if (g->mon == m)
			ghost_destroy(g);
	}
}

static void
ghosts_shift(Monitor *m, int dx, int dy)
{
	Ghost *g;

	if (!ghosts_ready)
		return;
	wl_list_for_each(g, &ghosts, link) {
		if (g->mon != m || !(g->tags & m->tagset[m->seltags]))
			continue;
		g->wx += dx;
		g->wy += dy;
	}
}

void
start_close_animation(Client *c)
{
	Ghost *g;
	Monitor *m = c->mon;
	struct wlr_scene_tree *parent;
	const float *col;

	if (!config.animateclose || config.closeduration <= 0.0 || !c->last_buf)
		goto out;
	if (client_is_unmanaged(c) || !m || !m->wlr_output->enabled
			|| c->isfullscreen || c->isfakefullscreen || !VISIBLEON(c, m))
		goto out;
	if (c->geom.width <= 2 * (int)c->bw || c->geom.height <= 2 * (int)c->bw + (int)c->th)
		goto out;

	if (!ghosts_ready) {
		wl_list_init(&ghosts);
		ghosts_ready = 1;
	}
	g = ecalloc(1, sizeof(*g));
	g->mon = m;
	g->tags = c->tags;
	g->wx = c->geom.x;
	g->wy = c->geom.y;
	g->ww = c->geom.width;
	g->wh = c->geom.height;
	g->gbw = (int)c->bw;
	g->gth = (int)c->th;
	g->gtab = titlebar_is_tab(c) ? c->title_tab_world : 0;
	g->start_ms = eve_monotonic_ms();

	/* Not inside layers[]: xytonode() only hit-tests those, so the ghost
	 * can never swallow pointer focus or hide the windows under it. */
	parent = &scene->tree;
	g->tree = wlr_scene_tree_create(parent);
	wlr_scene_node_place_above(&g->tree->node, &layers[LyrFloat]->node);
	col = c->outer_border[0]->color;
	memcpy(g->col, col, sizeof(g->col));
	g->bg = wlr_scene_rect_create(g->tree, 1, 1, g->col);
	if (g->gtab)
		g->tab = wlr_scene_rect_create(g->tree, 1, 1, g->col);
	g->buf = wlr_scene_buffer_create(g->tree, c->last_buf); /* takes its own lock */
	wl_list_insert(&ghosts, &g->link);
	wlr_output_schedule_frame(m->wlr_output);

out:
	if (c->last_buf) {
		wlr_buffer_unlock(c->last_buf);
		c->last_buf = NULL;
	}
}

static void
ghosts_frame(Monitor *m, uint64_t now)
{
	Ghost *g, *tmp;
	double s = m->zoom_scale;

	if (!ghosts_ready)
		return;
	wl_list_for_each_safe(g, tmp, &ghosts, link) {
		double t, e, k, w, h, cx, cy;

		if (g->mon != m)
			continue;
		t = (double)(now - g->start_ms) / (config.closeduration * 1000.0);
		if (t >= 1.0) {
			ghost_destroy(g);
			continue;
		}
		e = bezier_ease(config.closebezier, t);
		if (e < 0.0) e = 0.0;
		if (e > 1.0) e = 1.0;
		/* shrinks only down to closescale, fades out completely */
		k = 1.0 - (1.0 - config.closescale) * e;

		w  = g->ww * s * k;
		h  = g->wh * s * k;
		cx = (g->wx + g->ww / 2.0) * s + m->zoom_pan_x;
		cy = (g->wy + g->wh / 2.0) * s + m->zoom_pan_y;

		wlr_scene_node_set_enabled(&g->tree->node,
				(g->tags & m->tagset[m->seltags]) != 0);
		wlr_scene_node_set_position(&g->tree->node,
				(int)llround(cx - w / 2.0), (int)llround(cy - h / 2.0));
		{
			int top = g->tab ? (int)llround(g->gth * s * k) : 0;
			wlr_scene_node_set_position(&g->bg->node, 0, top);
			wlr_scene_rect_set_size(g->bg,
					MAX(1, (int)llround(w)), MAX(1, (int)llround(h) - top));
			if (g->tab) {
				wlr_scene_node_set_enabled(&g->tab->node, top > 0);
				wlr_scene_rect_set_size(g->tab,
						MAX(1, (int)llround(g->gtab * s * k)), MAX(1, top));
			}
		}
		/* fade out together with the shrink */
		{
			double fd = 1.0 - e * config.closefade;
			float fade = (float)(fd < 0.0 ? 0.0 : fd), fc[4];
			int i;
			for (i = 0; i < 4; i++)
				fc[i] = g->col[i] * fade;
			wlr_scene_rect_set_color(g->bg, fc);
			if (g->tab) wlr_scene_rect_set_color(g->tab, fc);
			wlr_scene_buffer_set_opacity(g->buf, fade);
		}
		wlr_scene_node_set_position(&g->buf->node,
				(int)llround((double)g->gbw * s * k),
				(int)llround((double)(g->gbw + g->gth) * s * k));
		wlr_scene_buffer_set_dest_size(g->buf,
				MAX(1, (int)llround((g->ww - 2.0 * g->gbw) * s * k)),
				MAX(1, (int)llround((g->wh - 2.0 * g->gbw - g->gth) * s * k)));
		wlr_output_schedule_frame(m->wlr_output);
	}
}

/* Shifts the whole visible canvas of m by (dx, dy): the same operation
 * movecanvas()/centerwindow() always did, factored out so animations can
 * apply it a few pixels per frame. */
void
canvas_shift(Monitor *m, int dx, int dy)
{
	Client *c;
	int tagidx;

	if (!m || !m->canvas || (dx == 0 && dy == 0))
		return;
	tagidx = getcurrenttag(m);
	m->canvas[tagidx].cx += dx;
	m->canvas[tagidx].cy += dy;
	wl_list_for_each(c, &clients, link) {
		if (!VISIBLEON(c, m))
			continue;
		c->geom.x += dx;
		c->geom.y += dy;
	}
	ghosts_shift(m, dx, dy);
	zoom_apply(m);
}

void
anim_cancel(Monitor *m)
{
	if (!m)
		return;
	m->pan_active = 0;
	m->fling_active = 0;
	if (m->cdrag_x != 0.0 || m->cdrag_y != 0.0) { /* land the eased drag now */
		int fx = (int)llround(m->cdrag_x), fy = (int)llround(m->cdrag_y);

		m->cdrag_x = m->cdrag_y = 0.0;
		if (m->canvas && getcurrenttag(m) == m->cdrag_tag)
			canvas_shift(m, fx, fy);
	}
}

/* Pan the canvas by (dx, dy) -- instantly, or eased over panduration. The
 * target is always computed by the caller from the *current* geometry, so a
 * new request simply replaces a running one (no distance gets lost). */
void
canvas_pan_request(Monitor *m, int dx, int dy)
{
	if (!m || !m->canvas || (dx == 0 && dy == 0))
		return;
	m->fling_active = 0;
	if (!config.animatepan || config.panduration <= 0.0 || !m->wlr_output->enabled) {
		m->pan_active = 0;
		canvas_shift(m, dx, dy);
		return;
	}
	m->pan_tag = getcurrenttag(m);
	m->pan_total_x = dx;
	m->pan_total_y = dy;
	m->pan_applied_x = 0;
	m->pan_applied_y = 0;
	m->pan_start_ms = 0; /* latched on the first frame */
	m->pan_active = 1;
	wlr_output_schedule_frame(m->wlr_output);
}

static void
pan_frame(Monitor *m, uint64_t now)
{
	double t, u;
	int tx, ty, ddx, ddy;

	if (!m->pan_active)
		return;
	if (getcurrenttag(m) != m->pan_tag) { /* tag switched under us */
		m->pan_active = 0;
		return;
	}
	if (!m->pan_start_ms)
		m->pan_start_ms = now;

	t = (double)(now - m->pan_start_ms) / (config.panduration * 1000.0);
	if (t > 1.0)
		t = 1.0;
	u = bezier_ease(config.panbezier, t);

	if (t >= 1.0) {
		tx = m->pan_total_x;
		ty = m->pan_total_y;
	} else {
		tx = (int)llround((double)m->pan_total_x * u);
		ty = (int)llround((double)m->pan_total_y * u);
	}
	ddx = tx - m->pan_applied_x;
	ddy = ty - m->pan_applied_y;
	m->pan_applied_x = tx;
	m->pan_applied_y = ty;
	canvas_shift(m, ddx, ddy);

	if (t >= 1.0)
		m->pan_active = 0;
	else
		wlr_output_schedule_frame(m->wlr_output);
}

/* ---- fling velocity tracking ------------------------------------------ */

#define VT_N 16
#define VT_WINDOW_MS 100 /* velocity is measured over the last 100 ms ... */
#define VT_STALE_MS   70 /* ... and discarded if the pointer rested this long */
static struct { double x, y; uint64_t t; } vt_s[VT_N];
static int vt_n = 0, vt_head = 0;

void
vtrack_reset(void)
{
	vt_n = 0;
	vt_head = 0;
}

void
vtrack_add(double x, double y)
{
	vt_s[vt_head].x = x;
	vt_s[vt_head].y = y;
	vt_s[vt_head].t = eve_monotonic_ms();
	vt_head = (vt_head + 1) % VT_N;
	if (vt_n < VT_N)
		vt_n++;
}

/* Velocity in px/s over the last VT_WINDOW_MS; 0 if the pointer stopped
 * before release (so "drag, hold still, let go" does not throw anything). */
int
vtrack_velocity(double *vx, double *vy)
{
	uint64_t now = eve_monotonic_ms();
	double x0, y0, x1, y1, dt;
	uint64_t t0, t1;
	int i, last;

	if (vt_n < 2)
		return 0;
	last = (vt_head + VT_N - 1) % VT_N;
	x1 = vt_s[last].x; y1 = vt_s[last].y; t1 = vt_s[last].t;
	if (now - t1 > VT_STALE_MS)
		return 0;
	x0 = x1; y0 = y1; t0 = t1;
	for (i = 1; i < vt_n; i++) {
		int idx = (last + VT_N - i) % VT_N;
		if (t1 - vt_s[idx].t > VT_WINDOW_MS)
			break;
		x0 = vt_s[idx].x; y0 = vt_s[idx].y; t0 = vt_s[idx].t;
	}
	dt = (double)(t1 - t0) / 1000.0;
	if (dt < 0.010)
		return 0;
	*vx = (x1 - x0) / dt;
	*vy = (y1 - y0) / dt;
	return 1;
}

/* Clamp (vx, vy) to inertiamaxspeed; returns 0 if it is below inertialaunch. */
static int
inertia_clamp(double *vx, double *vy)
{
	double sp = hypot(*vx, *vy);

	if (sp < config.inertialaunch)
		return 0;
	if (sp > config.inertiamaxspeed) {
		*vx *= config.inertiamaxspeed / sp;
		*vy *= config.inertiamaxspeed / sp;
	}
	return 1;
}

/* ---- window inertia ---------------------------------------------------- */

void
glide_start(Client *c, double vx, double vy)
{
	if (!c || !c->mon || !inertia_clamp(&vx, &vy))
		return;
	c->glide_vx = vx;
	c->glide_vy = vy;
	c->glide_ax = 0.0;
	c->glide_ay = 0.0;
	c->glide_last_ms = eve_monotonic_ms();
	c->gliding = 1;
	wlr_output_schedule_frame(c->mon->wlr_output);
}

static void
glide_frame(Monitor *m, uint64_t now)
{
	Client *c;
	double f = config.inertiafriction;

	if (f < 0.01)
		f = 0.01;

	wl_list_for_each(c, &clients, link) {
		double dt, k;
		int ddx, ddy;

		if (!c->gliding || c->mon != m)
			continue;
		if (!client_surface(c)->mapped || c->isfullscreen || !VISIBLEON(c, m)) {
			c->gliding = 0;
			continue;
		}
		dt = now > c->glide_last_ms ? (double)(now - c->glide_last_ms) / 1000.0 : 0.0;
		c->glide_last_ms = now;
		if (dt > 0.05)
			dt = 0.05; /* a stalled frame must not teleport the window */

		/* v' = -f v  =>  v(t) = v0 e^(-f t), distance = v0 (1 - e^(-f t)) / f.
		 * Exact for any frame time, so it behaves the same at 60 and 240 Hz. */
		k = exp(-f * dt);
		c->glide_ax += c->glide_vx * (1.0 - k) / f;
		c->glide_ay += c->glide_vy * (1.0 - k) / f;
		c->glide_vx *= k;
		c->glide_vy *= k;

		ddx = (int)c->glide_ax;
		ddy = (int)c->glide_ay;
		c->glide_ax -= ddx;
		c->glide_ay -= ddy;
		if (ddx || ddy)
			canvas_move_window(c, c->geom.x + ddx, c->geom.y + ddy);

		if (hypot(c->glide_vx, c->glide_vy) < config.inertiastop)
			c->gliding = 0;
		else
			wlr_output_schedule_frame(m->wlr_output);
	}
}

/* ---- canvas inertia ---------------------------------------------------- */

void
fling_start(Monitor *m, double vx, double vy)
{
	if (!m || !m->canvas || !inertia_clamp(&vx, &vy))
		return;
	m->pan_active = 0;
	m->fling_vx = vx;
	m->fling_vy = vy;
	m->fling_ax = 0.0;
	m->fling_ay = 0.0;
	m->fling_tag = getcurrenttag(m);
	m->fling_last_ms = eve_monotonic_ms();
	m->fling_active = 1;
	wlr_output_schedule_frame(m->wlr_output);
}

static void
fling_frame(Monitor *m, uint64_t now)
{
	double f = config.inertiafriction, dt, k;
	int ddx, ddy;

	if (!m->fling_active)
		return;
	if (f < 0.01)
		f = 0.01;
	if (getcurrenttag(m) != m->fling_tag) {
		m->fling_active = 0;
		return;
	}
	dt = now > m->fling_last_ms ? (double)(now - m->fling_last_ms) / 1000.0 : 0.0;
	m->fling_last_ms = now;
	if (dt > 0.05)
		dt = 0.05;

	k = exp(-f * dt);
	m->fling_ax += m->fling_vx * (1.0 - k) / f;
	m->fling_ay += m->fling_vy * (1.0 - k) / f;
	m->fling_vx *= k;
	m->fling_vy *= k;

	ddx = (int)m->fling_ax;
	ddy = (int)m->fling_ay;
	m->fling_ax -= ddx;
	m->fling_ay -= ddy;
	canvas_shift(m, ddx, ddy);

	if (hypot(m->fling_vx, m->fling_vy) < config.inertiastop)
		m->fling_active = 0;
	else
		wlr_output_schedule_frame(m->wlr_output);
}

/* ---- eased window drag ------------------------------------------------- */

/* The pointer (after magnetic snapping) only sets the target; the window
 * follows it with exponential smoothing, so it trails the pointer slightly
 * and glides the few pixels into / out of a snap instead of jumping. */
static void
drag_follow(Client *c, int x, int y)
{
	if (!c->mon || !client_surface(c)->mapped)
		return;
	if (config.dragsmooth <= 0.0 || !c->mon->wlr_output->enabled) {
		c->dragging = 0;
		canvas_move_window(c, x, y);
		return;
	}
	if (!c->dragging) {
		c->drag_rx = c->drag_ry = 0.0;
		c->drag_last_ms = eve_monotonic_ms();
		c->dragging = 1;
	}
	c->drag_tx = x;
	c->drag_ty = y;
	wlr_output_schedule_frame(c->mon->wlr_output);
}

static void
drag_frame(Monitor *m, uint64_t now)
{
	Client *c;

	wl_list_for_each(c, &clients, link) {
		double dt, k, fx, fy;
		int ddx, ddy, held;

		if (!c->dragging || c->mon != m)
			continue;
		held = (cursor_mode == CurMove && grabc == c);
		if (!client_surface(c)->mapped || c->isfullscreen || c->gliding
				|| (!held && !VISIBLEON(c, m))) {
			c->dragging = 0;
			continue;
		}
		dt = now > c->drag_last_ms ? (double)(now - c->drag_last_ms) / 1000.0 : 0.0;
		c->drag_last_ms = now;
		if (dt > 0.05)
			dt = 0.05;

		k = 1.0 - exp(-dt / config.dragsmooth);
		fx = (c->drag_tx - c->geom.x) * k + c->drag_rx;
		fy = (c->drag_ty - c->geom.y) * k + c->drag_ry;
		ddx = (int)fx; /* truncates toward zero: never overshoots */
		ddy = (int)fy;
		c->drag_rx = fx - ddx;
		c->drag_ry = fy - ddy;

		/* close enough: land exactly on the target */
		if (abs(c->drag_tx - c->geom.x - ddx) <= 1
				&& abs(c->drag_ty - c->geom.y - ddy) <= 1) {
			ddx = c->drag_tx - c->geom.x;
			ddy = c->drag_ty - c->geom.y;
			c->drag_rx = c->drag_ry = 0.0;
			if (ddx || ddy)
				canvas_move_window(c, c->drag_tx, c->drag_ty);
			if (!held)
				c->dragging = 0; /* released and settled */
			continue;
		}
		if (ddx || ddy)
			canvas_move_window(c, c->geom.x + ddx, c->geom.y + ddy);
		wlr_output_schedule_frame(m->wlr_output);
	}
}

/* ---- eased interactive resize ------------------------------------------ */

/* The pointer only sets the target size; the window follows it with the same
 * exponential smoothing as a dragged window, so it trails the pointer a
 * little.  Partners that resize along (magnetic dividers) use it as well, so
 * a shared edge stays shared while it eases. */
static void
resize_follow(Client *c, struct wlr_box geo)
{
	if (!c->mon || !client_surface(c)->mapped)
		return;
	if (config.resizesmooth <= 0.0 || !c->mon->wlr_output->enabled) {
		c->rs_active = 0;
		resize(c, geo, 1);
		return;
	}
	if (!c->rs_active) {
		c->rs_cx = c->geom.x;
		c->rs_cy = c->geom.y;
		c->rs_cw = c->geom.width;
		c->rs_ch = c->geom.height;
		c->rs_applied = c->geom;
		c->rs_last_ms = eve_monotonic_ms();
		c->rs_active = 1;
	}
	c->rs_tgt = geo;
	wlr_output_schedule_frame(c->mon->wlr_output);
}

static void
rs_frame(Monitor *m, uint64_t now)
{
	Client *c;

	wl_list_for_each(c, &clients, link) {
		double dt, k;
		int done;
		struct wlr_box box;

		if (!c->rs_active || c->mon != m)
			continue;
		if (!client_surface(c)->mapped || c->isfullscreen) {
			c->rs_active = 0;
			continue;
		}
		dt = now > c->rs_last_ms ? (double)(now - c->rs_last_ms) / 1000.0 : 0.0;
		c->rs_last_ms = now;
		if (dt > 0.05)
			dt = 0.05;
		k = 1.0 - exp(-dt / config.resizesmooth);

		c->rs_cx += (c->rs_tgt.x - c->rs_cx) * k;
		c->rs_cy += (c->rs_tgt.y - c->rs_cy) * k;
		c->rs_cw += (c->rs_tgt.width - c->rs_cw) * k;
		c->rs_ch += (c->rs_tgt.height - c->rs_ch) * k;

		done = fabs(c->rs_tgt.x - c->rs_cx) < 0.5
			&& fabs(c->rs_tgt.y - c->rs_cy) < 0.5
			&& fabs(c->rs_tgt.width - c->rs_cw) < 0.5
			&& fabs(c->rs_tgt.height - c->rs_ch) < 0.5;
		if (done)
			box = c->rs_tgt; /* land exactly on the target */
		else {
			box.x = (int)llround(c->rs_cx);
			box.y = (int)llround(c->rs_cy);
			box.width = (int)llround(c->rs_cw);
			box.height = (int)llround(c->rs_ch);
		}
		if (box.x != c->rs_applied.x || box.y != c->rs_applied.y
				|| box.width != c->rs_applied.width
				|| box.height != c->rs_applied.height) {
			c->rs_applied = box;
			resize(c, box, 1);
		}
		if (done)
			c->rs_active = 0;
		else
			wlr_output_schedule_frame(m->wlr_output);
	}
}

/* Eased canvas drag: the pointer adds to a pending pan, and each frame
 * applies a share of it, so the canvas trails the pointer a little. */
static void
cdrag_frame(Monitor *m, uint64_t now)
{
	double dt, k, fx, fy;
	int ddx, ddy;

	if (m->cdrag_x == 0.0 && m->cdrag_y == 0.0)
		return;
	if (!m->canvas || getcurrenttag(m) != m->cdrag_tag || config.canvassmooth <= 0.0) {
		m->cdrag_x = m->cdrag_y = 0.0; /* tag switched under us */
		return;
	}
	dt = now > m->cdrag_last_ms ? (double)(now - m->cdrag_last_ms) / 1000.0 : 0.0;
	m->cdrag_last_ms = now;
	if (dt > 0.05)
		dt = 0.05;

	k = 1.0 - exp(-dt / config.canvassmooth);
	fx = m->cdrag_x * k + m->cdrag_rx;
	fy = m->cdrag_y * k + m->cdrag_ry;
	ddx = (int)fx;
	ddy = (int)fy;
	m->cdrag_rx = fx - ddx;
	m->cdrag_ry = fy - ddy;

	if (fabs(m->cdrag_x - ddx) <= 1.0 && fabs(m->cdrag_y - ddy) <= 1.0) {
		ddx = (int)llround(m->cdrag_x); /* settle exactly */
		ddy = (int)llround(m->cdrag_y);
		m->cdrag_x = m->cdrag_y = 0.0;
		m->cdrag_rx = m->cdrag_ry = 0.0;
		canvas_shift(m, ddx, ddy);
		return;
	}
	m->cdrag_x -= ddx;
	m->cdrag_y -= ddy;
	canvas_shift(m, ddx, ddy);
	wlr_output_schedule_frame(m->wlr_output);
}

/* Called once per frame from rendermon(), before the scene is built. */
void
anim_frame(Monitor *m)
{
	uint64_t now = eve_monotonic_ms();

	cdrag_frame(m, now);
	drag_frame(m, now);
	rs_frame(m, now);

	pan_frame(m, now);
	fling_frame(m, now);
	ghosts_frame(m, now);
	/* windows glide independently of the canvas */
	{
		Client *c;
		int any = 0;
		wl_list_for_each(c, &clients, link) {
			if (c->gliding && c->mon == m) {
				any = 1;
				break;
			}
		}
		if (any)
			glide_frame(m, eve_monotonic_ms());
	}
}

/* animation end */

/* zoom */

void
popup_zoom_destroy(struct wl_listener *listener, void *data)
{
	PopupZoomData *pzd = wl_container_of(listener, pzd, destroy);
	wl_list_remove(&pzd->commit.link);
	wl_list_remove(&pzd->destroy.link);
	wl_list_remove(&pzd->link);
	free(pzd);
}

void
popup_zoom_commit(struct wl_listener *listener, void *data)
{
	double s, px, py;
	Client *c;
	Monitor *m;
	PopupZoomData *pzd = wl_container_of(listener, pzd, commit);

	if (!pzd->client || !pzd->client->mon || !pzd->node)
		return;
	if (!pzd->popup->base || !pzd->popup->base->surface->mapped)
		return;

	c = pzd->client;
	m = c->mon;
	s = m->zoom_scale;
	wlr_xdg_popup_get_position(pzd->popup, &px, &py);

	if (fabs(s - 1.0) < 1e-9) {
		wlr_scene_node_set_position(pzd->node, (int)llround(px), (int)llround(py));
		return;
	}

	/* zoom */
	wlr_scene_node_set_position(pzd->node,
		(int)llround(px * s),
		(int)llround(py * s));
	/* zoom end */
}

void
zoom_scale_buffers(struct wlr_scene_buffer *buf, int sx, int sy, void *data)
{
	Client *c = data;
	Monitor *m;
	struct wlr_scene_surface *ss;
	struct wlr_surface *surf;
	double s;
	int lw, lh;

	(void)sx; (void)sy;

	if (!c || !(m = c->mon) || !buf->buffer)
		return;

	/* the titlebar text is sized by titlebar_layout(), not here */
	if ((c->title_text && buf == c->title_text)
			|| (c->title_right && buf == c->title_right))
		return;

	if (c->isfullscreen) {
		wlr_scene_buffer_set_dest_size(buf, 0, 0);
		return;
	}

	s = m->zoom_scale;
	if (fabs(s - 1.0) < 1e-9) {
		wlr_scene_buffer_set_dest_size(buf, 0, 0);
		return;
	}

	ss = wlr_scene_surface_try_from_buffer(buf);
	if (ss && (surf = ss->surface)) {
		if (surf->current.viewport.has_dst) {
			lw = surf->current.viewport.dst_width;
			lh = surf->current.viewport.dst_height;
		} else {
			lw = surf->current.width;
			lh = surf->current.height;
		}
		if (lw <= 0 || lh <= 0) {
			lw = buf->buffer->width;
			lh = buf->buffer->height;
		}
	} else {
		lw = buf->buffer->width;
		lh = buf->buffer->height;
	}

	{
		int _bw     = (int)llround((double)c->bw * s);
		int _th     = (int)llround((double)c->th * s);
		int gw      = (int)llround((double)c->geom.width  * s);
		int gh      = (int)llround((double)c->geom.height * s);
		int inner_w = MAX(1, gw - 2 * _bw);
		int inner_h = MAX(1, gh - 2 * _bw - _th);

		if (ss && ss->surface == client_surface(c)) {
			wlr_scene_buffer_set_dest_size(buf, inner_w, inner_h);
			return;
		}

		{
			double cw = (double)MAX(1, c->geom.width  - 2 * (int)c->bw);
			double ch = (double)MAX(1, c->geom.height - 2 * (int)c->bw - (int)c->th);
			wlr_scene_buffer_set_dest_size(buf,
				MAX(1, (int)llround((double)lw * (double)inner_w / cw)),
				MAX(1, (int)llround((double)lh * (double)inner_h / ch)));
		}
	}
}

/* ------------------------------------------------------------------ */
/* titlebar                                                            */
/* ------------------------------------------------------------------ */
/*
 * Every managed window gets a titlebar: a rectangle (title_bg) plus the title
 * text (title_text, a scene buffer holding pre-rendered pixels) on top of the
 * window.  It is part of the window, so c->geom covers titlebar + client and
 * both borders are drawn around the whole thing; the client surface sits
 * below the titlebar at (bw, bw + th).  th is 0 for fullscreen windows and
 * for unmanaged X11 windows, which have no decorations at all.
 */

#ifndef DRM_FORMAT_ARGB8888
#define DRM_FORMAT_ARGB8888 0x34325241 /* fourcc_code('A', 'R', '2', '4') */
#endif

typedef struct {
	struct wlr_buffer base;
	uint32_t *data; /* premultiplied ARGB8888, base.width * base.height */
} TitleBuffer;

static void
titlebuf_destroy(struct wlr_buffer *wbuf)
{
	TitleBuffer *tb = wl_container_of(wbuf, tb, base);
	free(tb->data);
	free(tb);
}

static bool
titlebuf_begin_access(struct wlr_buffer *wbuf, uint32_t flags,
		void **data, uint32_t *format, size_t *stride)
{
	TitleBuffer *tb = wl_container_of(wbuf, tb, base);
	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
		return false;
	*data = tb->data;
	*format = DRM_FORMAT_ARGB8888;
	*stride = (size_t)wbuf->width * 4;
	return true;
}

static void
titlebuf_end_access(struct wlr_buffer *wbuf)
{
	(void)wbuf;
}

static const struct wlr_buffer_impl titlebuf_impl = {
	.destroy = titlebuf_destroy,
	.begin_data_ptr_access = titlebuf_begin_access,
	.end_data_ptr_access = titlebuf_end_access,
};

static const float *
titlebar_bg_color(int state)
{
	switch (state) {
	case TitleFocused: return focused_titlebar_color;
	case TitleUrgent:  return urgent_titlebar_color;
	default:           return unfocused_titlebar_color;
	}
}

static const float *
titlebar_fg_color(int state)
{
	switch (state) {
	case TitleFocused: return focused_titlebar_text_color;
	case TitleUrgent:  return urgent_titlebar_text_color;
	default:           return unfocused_titlebar_text_color;
	}
}

/* Border width + titlebar height for a client; fullscreen/unmanaged get none. */
static void
client_apply_decoration(Client *c, int enabled)
{
	c->ibw = enabled ? innerborderpx : 0;
	c->mbw = enabled ? middleborderpx : 0;
	c->obw = enabled ? outerborderpx : 0;
	c->bw = c->ibw + c->mbw + c->obw;
	c->th = enabled ? titlebar_height : 0;
}

/* Colours of all three borders and of the titlebar for one focus state. */
static void
client_set_state(Client *c, int state)
{
	switch (state) {
	case TitleFocused:
		client_set_border_color(c, focused_inner_border_color,
				focused_middle_border_color,
				focused_outer_border_color);
		break;
	case TitleUrgent:
		client_set_border_color(c, urgent_inner_border_color,
				urgent_middle_border_color,
				urgent_outer_border_color);
		break;
	default:
		client_set_border_color(c, unfocused_inner_border_color,
				unfocused_middle_border_color,
				unfocused_outer_border_color);
		break;
	}
	titlebar_set_state(c, state);
}

static void
titlebar_create(Client *c)
{
	int layer, side;

	c->title_tab_world = c->title_tab_px = c->title_tab_h = 0;
	c->title_state = c->isurgent ? TitleUrgent : TitleUnfocused;
	c->title_bg = wlr_scene_rect_create(c->scene, 0, 0,
			titlebar_bg_color(c->title_state));
	c->title_bg->node.data = c;
	for (layer = 0; layer < 3; layer++) {
		for (side = 0; side < 3; side++) {
			struct wlr_scene_rect *r = wlr_scene_rect_create(c->scene, 0, 0,
					titlebar_bg_color(c->title_state));
			c->title_tab_border[layer][side] = r;
			r->node.data = c;
			wlr_scene_node_set_enabled(&r->node, false);
		}
	}
	/* no buffer yet: the first layout renders the title */
	c->title_text = wlr_scene_buffer_create(c->scene, NULL);
	c->title_text->node.data = c;
	c->title_right = wlr_scene_buffer_create(c->scene, NULL);
	c->title_right->node.data = c;
	c->title_dirty = 1;
	c->title_nat_w = c->title_avail_w = 0;
	c->title_label[0] = c->age_str[0] = '\0';
	c->right_w = 0;
	c->born_ms = eve_monotonic_ms();
	c->pid = client_get_pid(c);
	c->fg_name[0] = '\0';
}

static void
titlebar_set_state(Client *c, int state)
{
	c->title_state = state;
	if (!c->title_bg)
		return;
	wlr_scene_rect_set_color(c->title_bg, titlebar_bg_color(state));
	c->title_dirty = 1;
	/* redraws the text in the new colour and repositions everything */
	zoom_update_scene_client(c);
}

/* Left text: what the window is.  For a terminal that is the program running
 * in the foreground of it (nvim, htop ...); otherwise the app id / X11 class
 * (foot, zen-browser ...), and the window title when there is none. */
static void
titlebar_label(Client *c, char *buf, size_t n)
{
	const char *id = c->fg_name[0] ? c->fg_name : client_get_appid(c);

	if (!id || !*id || !strcmp(id, "broken"))
		id = client_get_titlebar_text(c);
	snprintf(buf, n, "%s", id ? id : "");
}

static int
client_get_pid(Client *c)
{
	int pid = 0;

#ifdef XWAYLAND
	if (client_is_x11(c))
		return c->surface.xwayland->pid;
#endif
	wl_client_get_credentials(c->surface.xdg->client->client, &pid, NULL, NULL);
	return pid;
}

/* tty_nr and foreground process group of the controlling terminal of pid */
static int
proc_tty(int pid, int *tty, int *tpgid)
{
	char path[64], line[512], *p;
	FILE *f;
	int ppid, pgrp, sid;
	char state;

	snprintf(path, sizeof(path), "/proc/%d/stat", pid);
	if (!(f = fopen(path, "r")))
		return 0;
	p = fgets(line, sizeof(line), f);
	fclose(f);
	if (!p || !(p = strrchr(line, ')')))	/* comm may hold spaces/parens */
		return 0;
	return sscanf(p + 1, " %c %d %d %d %d %d", &state, &ppid, &pgrp, &sid,
			tty, tpgid) == 6;
}

static int
is_shell(const char *name)
{
	static const char *shells[] = { "sh", "bash", "zsh", "fish", "dash", "ash",
		"ksh", "csh", "tcsh", "nu", "xonsh", "elvish", "login", NULL };
	int i;

	for (i = 0; shells[i]; i++)
		if (!strcmp(name, shells[i]))
			return 1;
	return 0;
}

/* Name of the program in the foreground of the terminal that process pid
 * runs (a terminal emulator starts the shell as its child on a pty).  Empty
 * when pid has no such child, or only an idle shell is in the foreground. */
static void
client_fg_name(int pid, char *out, size_t n)
{
	char path[96], buf[1024], comm[64];
	DIR *d;
	struct dirent *e;
	FILE *f;
	char *tok, *save;
	int child, tty, tpgid;
	size_t len;

	out[0] = '\0';
	if (pid <= 1)
		return;
	snprintf(path, sizeof(path), "/proc/%d/task", pid);
	if (!(d = opendir(path)))
		return;
	while ((e = readdir(d))) {
		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%d/task/%s/children", pid, e->d_name);
		if (!(f = fopen(path, "r")))
			continue;
		len = fread(buf, 1, sizeof(buf) - 1, f);
		fclose(f);
		buf[len] = '\0';
		for (tok = strtok_r(buf, " \n", &save); tok; tok = strtok_r(NULL, " \n", &save)) {
			child = atoi(tok);
			if (child <= 0 || !proc_tty(child, &tty, &tpgid) || tty <= 0 || tpgid <= 0)
				continue;
			snprintf(path, sizeof(path), "/proc/%d/comm", tpgid);
			if (!(f = fopen(path, "r")))
				continue;
			if (!fgets(comm, sizeof(comm), f)) {
				fclose(f);
				continue;
			}
			fclose(f);
			comm[strcspn(comm, "\n")] = '\0';
			if (!*comm || is_shell(comm))
				continue;
			snprintf(out, n, "%s", comm);
			closedir(d);
			return;
		}
	}
	closedir(d);
}

/* Right text: how long the window has been alive. */
static void
titlebar_age(Client *c, char *buf, size_t n)
{
	unsigned long long t = (eve_monotonic_ms() - c->born_ms) / 1000;

	if (t < 60)
		snprintf(buf, n, "%llus", t);
	else if (t < 3600)
		snprintf(buf, n, "%llum%02llus", t / 60, t % 60);
	else if (t < 86400)
		snprintf(buf, n, "%lluh%02llum", t / 3600, t % 3600 / 60);
	else
		snprintf(buf, n, "%llud%02lluh", t / 86400, t % 86400 / 3600);
}

/* Turn rendered pixels into the content of a scene buffer (NULL clears). */
static void
titlebar_set_pixels(struct wlr_scene_buffer *sb, uint32_t *px, int w, int h)
{
	TitleBuffer *tb;

	if (!px) {
		wlr_scene_buffer_set_buffer(sb, NULL);
		return;
	}
	tb = ecalloc(1, sizeof(*tb));
	wlr_buffer_init(&tb->base, &titlebuf_impl, w, h);
	tb->data = px;
	wlr_scene_buffer_set_buffer(sb, &tb->base);
	wlr_buffer_drop(&tb->base); /* the scene buffer holds its own reference */
}

/* Redraw the texts if the label, the age, the colours or the available width
 * changed in a way that matters.  Cheap when nothing changed, so it is fine
 * to call it from every layout pass. */
static void
titlebar_update_text(Client *c)
{
	int avail, left_avail, w = 0, nat = 0;
	uint32_t *px;
	char label[sizeof(c->title_label)], age[sizeof(c->age_str)];
	const float *fg;

	if (!c->title_text || !c->title_right)
		return;

	if (titlebar_is_tab(c)) {
		int inner = MAX(1, (int)c->geom.width-2*(int)c->bw);
		int cap = MAX(1, MIN(inner, MIN(360, c->geom.width/3*2-2*(int)c->bw)));
		int pad = MIN((int)titlebar_padding, MAX(0,(cap-1)/2));
		int height = (int)c->th-(int)c->bw;
		avail = cap-2*pad;
		c->title_tab_pad = pad;
		titlebar_label(c, label, sizeof(label));
		if (c->title_dirty || !c->title_text->buffer
				|| c->title_avail_w != avail || strcmp(label,c->title_label)
				|| c->title_text->buffer->height != height) {
			px = titlebar_text_render(label, avail, height,
					titlebar_fg_color(c->title_state), &w, &nat);
			titlebar_set_pixels(c->title_text, px, w, height);
			c->title_nat_w = nat;
			c->title_avail_w = avail;
			snprintf(c->title_label,sizeof(c->title_label),"%s",label);
		}
		if (c->title_right->buffer)
			wlr_scene_buffer_set_buffer(c->title_right, NULL);
		c->right_w = 0;
		c->age_str[0] = '\0';
		w = c->title_text->buffer ? c->title_text->buffer->width : 0;
		c->title_tab_world = MIN(cap, MAX(MIN(cap, 16), w+2*pad))+2*(int)c->bw;
		c->title_dirty = 0;
		return;
	}

	avail = (int)c->geom.width - 2 * (int)c->bw - 2 * (int)titlebar_padding;
	if (!c->th || avail <= 0 || !titlebar_font_ready()) {
		wlr_scene_buffer_set_buffer(c->title_text, NULL);
		wlr_scene_buffer_set_buffer(c->title_right, NULL);
		c->right_w = 0;
		c->title_label[0] = c->age_str[0] = '\0';
		c->title_dirty = 1;
		return;
	}
	fg = titlebar_fg_color(c->title_state);

	/* right: age of the window */
	titlebar_age(c, age, sizeof(age));
	if (c->title_dirty || !c->title_right->buffer
			|| strcmp(age, c->age_str)) {
		px = titlebar_text_render(age, avail, (int)c->th, fg, &w, NULL);
		snprintf(c->age_str, sizeof(c->age_str), "%s", age);
		c->right_w = px ? w : 0;
		titlebar_set_pixels(c->title_right, px, w, (int)c->th);
	}

	/* left: what the window is, in whatever room the age leaves */
	left_avail = avail - (c->right_w ? c->right_w + 2 * (int)titlebar_padding : 0);
	titlebar_label(c, label, sizeof(label));
	if (!*label) {
		wlr_scene_buffer_set_buffer(c->title_text, NULL);
		c->title_nat_w = 0;
		c->title_avail_w = left_avail;
		c->title_label[0] = '\0';
	} else if (c->title_dirty || !c->title_text->buffer
			|| strcmp(label, c->title_label)
			|| c->title_nat_w > left_avail
			|| c->title_nat_w > c->title_avail_w) {
		px = titlebar_text_render(label, left_avail, (int)c->th, fg, &w, &nat);
		c->title_nat_w = nat;
		c->title_avail_w = left_avail;
		snprintf(c->title_label, sizeof(c->title_label), "%s", label);
		titlebar_set_pixels(c->title_text, px, w, (int)c->th);
		if (!px && left_avail > 0)
			wlr_log(WLR_DEBUG, "titlebar: nothing rendered for \"%s\" "
					"(avail %d, height %u)", label, left_avail, c->th);
	}
	c->title_dirty = 0;
}

/* Tab geometry deliberately keeps the existing outer bounding box and
 * reserves the same world-space titlebar height as the full-width style.
 * A very thick border/short titlebar falls back to full to keep text legible. */
static int
titlebar_is_tab(const Client *c)
{
	return config.titlebar_style == TitlebarTab && !c->isfullscreen
			&& c->th > c->bw;
}

static int
titlebar_tab_hit(const Client *c, double x, double y)
{
	int sx, sy;
	return c->title_tab_px > 0 && c->title_tab_h > 0
			&& wlr_scene_node_coords(&c->scene->node, &sx, &sy)
			&& x >= sx && x < (double)sx + c->title_tab_px
			&& y >= sy && y < (double)sy + c->title_tab_h;
}

static void
titlebar_hide_tab(Client *c)
{
	int i, j;
	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++)
			wlr_scene_node_set_enabled(&c->title_tab_border[i][j]->node, false);
	c->title_tab_px = c->title_tab_h = c->title_tab_world = 0;
}

/* Draw the three existing theme rings around just the tab (no bottom edge:
 * its bottom is the same uninterrupted top border as the window body).
 * Round cumulative ring widths, so they always meet the client content
 * exactly, including at a fractional canvas zoom. */
static void
titlebar_layout_tab(Client *c, double s, int bw, int th, int gw)
{
	int i, j, pad, tw, cw, ch;
	int edge[4] = {0, (int)llround(c->obw*s),
		(int)llround((c->obw+c->mbw)*s), bw};
	const float *colors[3] = { c->outer_border[0]->color,
		c->middle_border[0]->color, c->inner_border[0]->color };
	int scaled = (int)llround(c->title_tab_world * s);

	tw = MAX(1, MIN(gw, scaled));
	cw = MAX(0, tw - 2*bw);
	ch = MAX(0, th-bw);
	pad = MIN((int)llround(c->title_tab_pad*s), MAX(0, (cw-1)/2));
	c->title_tab_px = tw;
	c->title_tab_h = th;

	wlr_scene_node_set_enabled(&c->title_bg->node, cw > 0 && ch > 0);
	wlr_scene_rect_set_size(c->title_bg, cw, ch);
	wlr_scene_node_set_position(&c->title_bg->node, bw, bw);
	wlr_scene_node_raise_to_top(&c->title_bg->node);
	wlr_scene_node_set_enabled(&c->title_right->node, false);
	wlr_scene_node_set_enabled(&c->title_text->node,
			c->title_text->buffer && cw > 2*pad && ch > 0);
	if (c->title_text->buffer && cw > 2*pad && ch > 0) {
		wlr_scene_buffer_set_dest_size(c->title_text,
				MAX(1, MIN(cw-2*pad, (int)llround(c->title_text->buffer->width*s))), ch);
		wlr_scene_node_set_position(&c->title_text->node, bw+pad, bw);
		wlr_scene_node_raise_to_top(&c->title_text->node);
	}

	for (i = 0; i < 3; i++) {
		int d = edge[i+1]-edge[i];
		int top = edge[i], w = MAX(0, tw-2*top), h = MAX(0, th-edge[i+1]);
		int xs[3] = {top, top, MAX(0,tw-edge[i+1])};
		int ys[3] = {top, edge[i+1], edge[i+1]};
		int ws[3] = {w, d, d};
		int hs[3] = {d, h, h};
		for (j = 0; j < 3; j++) {
			struct wlr_scene_rect *r = c->title_tab_border[i][j];
			wlr_scene_rect_set_color(r, colors[i]);
			wlr_scene_node_set_position(&r->node, xs[j], ys[j]);
			wlr_scene_rect_set_size(r, MAX(0,ws[j]), MAX(0,hs[j]));
			wlr_scene_node_set_enabled(&r->node, ws[j] > 0 && hs[j] > 0);
			wlr_scene_node_raise_to_top(&r->node);
		}
	}
}

/* Position and size the titlebar for zoom scale s.  bw_pos is the scaled
 * border width, the same value the client surface is offset by. */
static void
titlebar_layout(Client *c, double s, int bw_pos)
{
	int th_s, w_s, pad_s, tw;

	if (!c->title_bg || !c->title_text || !c->title_right)
		return;

	titlebar_update_text(c);

	th_s = (int)llround((double)c->th * s);
	w_s = (int)llround((double)c->geom.width * s) - 2 * bw_pos;
	if (titlebar_is_tab(c)) {
		titlebar_layout_tab(c, s, bw_pos, th_s, MAX(1,w_s+2*bw_pos));
		return;
	}
	titlebar_hide_tab(c);
	if (!c->th || th_s < 1 || w_s < 1) {
		wlr_scene_node_set_enabled(&c->title_bg->node, 0);
		wlr_scene_node_set_enabled(&c->title_text->node, 0);
		wlr_scene_node_set_enabled(&c->title_right->node, 0);
		return;
	}

	wlr_scene_node_set_enabled(&c->title_bg->node, 1);
	/* keep the bar above the client surface and the borders no matter what
	 * was added to the window's scene tree after it (no-op when on top) */
	wlr_scene_node_raise_to_top(&c->title_bg->node);
	wlr_scene_rect_set_size(c->title_bg, w_s, th_s);
	wlr_scene_node_set_position(&c->title_bg->node, bw_pos, bw_pos);

	pad_s = (int)llround((double)titlebar_padding * s);

	if (!c->title_text->buffer) {
		wlr_scene_node_set_enabled(&c->title_text->node, 0);
	} else {
		wlr_scene_node_set_enabled(&c->title_text->node, 1);
		wlr_scene_node_raise_to_top(&c->title_text->node);
		wlr_scene_node_set_position(&c->title_text->node, bw_pos + pad_s, bw_pos);
		if (fabs(s - 1.0) < 1e-9)
			wlr_scene_buffer_set_dest_size(c->title_text, 0, 0);
		else
			wlr_scene_buffer_set_dest_size(c->title_text,
					MAX(1, MIN((int)llround((double)c->title_text->buffer->width * s),
							w_s - 2 * pad_s)),
					th_s);
	}

	if (!c->title_right->buffer) {
		wlr_scene_node_set_enabled(&c->title_right->node, 0);
	} else {
		if (fabs(s - 1.0) < 1e-9) {
			tw = c->title_right->buffer->width;
			wlr_scene_buffer_set_dest_size(c->title_right, 0, 0);
		} else {
			tw = MAX(1, MIN((int)llround((double)c->title_right->buffer->width * s),
					w_s - 2 * pad_s));
			wlr_scene_buffer_set_dest_size(c->title_right, tw, th_s);
		}
		wlr_scene_node_set_enabled(&c->title_right->node, 1);
		wlr_scene_node_raise_to_top(&c->title_right->node);
		wlr_scene_node_set_position(&c->title_right->node,
				bw_pos + MAX(pad_s, w_s - pad_s - tw), bw_pos);
	}
}

/* Once a second: refresh the age shown on every visible window. */
static int
titlebar_tick(void *data)
{
	Client *c;
	char age[sizeof(c->age_str)], fg[sizeof(c->fg_name)];
	char label[sizeof(c->title_label)];

	(void)data;
	wl_list_for_each(c, &clients, link) {
		int changed;

		if (!c->title_right || !c->th || !c->mon || !VISIBLEON(c, c->mon)
				|| !client_surface(c)->mapped)
			continue;
		titlebar_age(c, age, sizeof(age));
		changed = !titlebar_is_tab(c) && strcmp(age, c->age_str) != 0;
		client_fg_name(c->pid, fg, sizeof(fg));
		if (strcmp(fg, c->fg_name)) {
			snprintf(c->fg_name, sizeof(c->fg_name), "%s", fg);
			changed = 1;
		}
		if (titlebar_is_tab(c)) {
			titlebar_label(c, label, sizeof(label));
			if (strcmp(label, c->title_label))
				changed = 1;
		}
		if (changed)
			zoom_update_scene_client(c);
	}
	if (titlebar_timer)
		wl_event_source_timer_update(titlebar_timer, TITLEBAR_TICK_MS);
	return 0;
}

/* ------------------------------------------------------------------ */
/* state file                                                          */
/* ------------------------------------------------------------------ */
/*
 * Feeds external tools such as leelacoord.  The tool creates an (empty)
 * $XDG_RUNTIME_DIR/loom-state while it runs; as long as that file exists
 * loom keeps its content current, otherwise this does nothing but a failed
 * open().  Coordinates are canvas units: the same numbers however the canvas
 * was panned or zoomed.
 */
void
statefile_update(void)
{
	static char last[1024];
	char path[512], buf[1024], title[160], app[96];
	const char *rt = getenv("XDG_RUNTIME_DIR");
	Monitor *m = selmon;
	Client *c;
	struct stat st;
	int fd, cx = 0, cy = 0, n;
	double s;
	size_t i;

	if (!rt || !m || !m->wlr_output)
		return;
	snprintf(path, sizeof(path), "%s/loom-state", rt);
	if ((fd = open(path, O_WRONLY | O_CLOEXEC)) < 0)
		return;

	s = m->zoom_scale > 0.0 ? m->zoom_scale : 1.0;
	if (m->canvas) {
		int tagidx = getcurrenttag(m);
		cx = m->canvas[tagidx].cx;
		cy = m->canvas[tagidx].cy;
	}
	n = snprintf(buf, sizeof(buf),
		"monitor %s %dx%d\ntag %d\n"
		"cursor %lld %lld\nview %lld %lld\ncanvas %d %d\nzoom %.2f\n",
		m->wlr_output->name, m->m.width, m->m.height, getcurrenttag(m) + 1,
		llround((cursor->x - m->zoom_pan_x) / s - cx),
		llround((cursor->y - m->zoom_pan_y) / s - cy),
		llround((m->m.x - m->zoom_pan_x) / s - cx),
		llround((m->m.y - m->zoom_pan_y) / s - cy),
		cx, cy, s);
	c = focustop(m);
	if (c && !client_is_unmanaged(c) && n > 0 && (size_t)n < sizeof(buf)) {
		const char *t = client_get_title(c), *a = client_get_appid(c);

		snprintf(title, sizeof(title), "%s", t ? t : "");
		snprintf(app, sizeof(app), "%s", a ? a : "");
		for (i = 0; title[i]; i++)
			if ((unsigned char)title[i] < 0x20)
				title[i] = ' ';
		for (i = 0; app[i]; i++)
			if ((unsigned char)app[i] < 0x20)
				app[i] = ' ';
		n += snprintf(buf + n, sizeof(buf) - (size_t)n,
			"win %d %d\nsize %d %d\napp %s\ntitle %s\n",
			c->geom.x - cx, c->geom.y - cy,
			c->geom.width, c->geom.height, app, title);
	}
	if (n < 0 || (size_t)n >= sizeof(buf))
		n = (int)strlen(buf);

	/* rewrite only on change, or when a freshly started tool got an empty file */
	if (fstat(fd, &st) == 0 && st.st_size > 0 && !strcmp(buf, last)) {
		close(fd);
		return;
	}
	snprintf(last, sizeof(last), "%s", buf);
	if (ftruncate(fd, 0) == 0 && write(fd, buf, (size_t)n) < 0)
		wlr_log(WLR_DEBUG, "statefile: write failed");
	close(fd);
}

void
zoom_update_scene_client(Client *c)
{
	Monitor *m = c->mon;
	double s;
	int gw, gh, w, h, ib, mb, ob, ib_s, mb_s, ob_s, bw_pos, th_s, body_y;

	if (!m || !client_surface(c)->mapped)
		return;

	s  = m->zoom_scale;
	w  = c->geom.width;
	h  = c->geom.height;
	ib = c->ibw;
	mb = c->mbw;
	ob = c->obw;

	if (c->isfullscreen) {
		int mo = ob + mb; /* inset of the inner ring from the window edge */

		wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
		wlr_scene_node_set_position(&c->scene_surface->node, c->bw, c->bw + c->th);
		wlr_scene_rect_set_size(c->inner_border[0], MAX(1, w - 2*mo), MAX(1, ib));
		wlr_scene_node_set_position(&c->inner_border[0]->node, mo, mo);
		wlr_scene_rect_set_size(c->inner_border[1], MAX(1, w - 2*mo), MAX(1, ib));
		wlr_scene_node_set_position(&c->inner_border[1]->node, mo, MAX(0, h - mo - ib));
		wlr_scene_rect_set_size(c->inner_border[2], MAX(1, ib), MAX(1, h - 2*mo));
		wlr_scene_node_set_position(&c->inner_border[2]->node, mo, mo);
		wlr_scene_rect_set_size(c->inner_border[3], MAX(1, ib), MAX(1, h - 2*mo));
		wlr_scene_node_set_position(&c->inner_border[3]->node, MAX(0, w - mo - ib), mo);
		wlr_scene_rect_set_size(c->middle_border[0], MAX(1, w - 2*ob), MAX(1, mb));
		wlr_scene_node_set_position(&c->middle_border[0]->node, ob, ob);
		wlr_scene_rect_set_size(c->middle_border[1], MAX(1, w - 2*ob), MAX(1, mb));
		wlr_scene_node_set_position(&c->middle_border[1]->node, ob, MAX(0, h - ob - mb));
		wlr_scene_rect_set_size(c->middle_border[2], MAX(1, mb), MAX(1, h - 2*ob));
		wlr_scene_node_set_position(&c->middle_border[2]->node, ob, ob);
		wlr_scene_rect_set_size(c->middle_border[3], MAX(1, mb), MAX(1, h - 2*ob));
		wlr_scene_node_set_position(&c->middle_border[3]->node, MAX(0, w - ob - mb), ob);
		wlr_scene_rect_set_size(c->outer_border[0], MAX(1, w), MAX(1, ob));
		wlr_scene_node_set_position(&c->outer_border[0]->node, 0, 0);
		wlr_scene_rect_set_size(c->outer_border[1], MAX(1, w), MAX(1, ob));
		wlr_scene_node_set_position(&c->outer_border[1]->node, 0, MAX(0, h - ob));
		wlr_scene_rect_set_size(c->outer_border[2], MAX(1, ob), MAX(1, h - 2*ob));
		wlr_scene_node_set_position(&c->outer_border[2]->node, 0, ob);
		wlr_scene_rect_set_size(c->outer_border[3], MAX(1, ob), MAX(1, h - 2*ob));
		wlr_scene_node_set_position(&c->outer_border[3]->node, MAX(0, w - ob), ob);
		titlebar_layout(c, 1.0, (int)c->bw);
		return;
	}

	gw     = MAX(1, (int)llround((double)w  * s));
	gh     = MAX(1, (int)llround((double)h  * s));
	bw_pos = (int)llround((double)c->bw * s);
	th_s   = (int)llround((double)c->th * s);
	ib_s   = (int)llround((double)ib * s);
	mb_s   = (int)llround((double)mb * s);
	ob_s   = (int)llround((double)ob * s);
	body_y = titlebar_is_tab(c) ? th_s : 0;
	if (titlebar_is_tab(c)) {
		/* Match the cumulative rings of the tab at fractional scales. */
		mb_s = (int)llround((ob+mb)*s)-ob_s;
		ib_s = bw_pos-ob_s-mb_s;
	}

	{
		int mo_s = ob_s + mb_s; /* inset of the inner ring from the window edge */

		wlr_scene_node_set_position(&c->scene->node,
				(int)llround((double)c->geom.x * s + m->zoom_pan_x),
				(int)llround((double)c->geom.y * s + m->zoom_pan_y));
		wlr_scene_node_set_position(&c->scene_surface->node, bw_pos, bw_pos + th_s);

		wlr_scene_rect_set_size(c->inner_border[0], MAX(0, gw - 2*mo_s), ib_s);
		wlr_scene_node_set_position(&c->inner_border[0]->node, mo_s, body_y + mo_s);
		wlr_scene_rect_set_size(c->inner_border[1], MAX(1, gw - 2*mo_s), ib_s);
		wlr_scene_node_set_position(&c->inner_border[1]->node, mo_s, MAX(0, gh - mo_s - ib_s));
		wlr_scene_rect_set_size(c->inner_border[2], ib_s, MAX(0, gh - body_y - 2*mo_s));
		wlr_scene_node_set_position(&c->inner_border[2]->node, mo_s, body_y + mo_s);
		wlr_scene_rect_set_size(c->inner_border[3], ib_s, MAX(1, gh - body_y - 2*mo_s));
		wlr_scene_node_set_position(&c->inner_border[3]->node, MAX(0, gw - mo_s - ib_s), body_y + mo_s);

		wlr_scene_rect_set_size(c->middle_border[0], MAX(0, gw - 2*ob_s), mb_s);
		wlr_scene_node_set_position(&c->middle_border[0]->node, ob_s, body_y + ob_s);
		wlr_scene_rect_set_size(c->middle_border[1], MAX(1, gw - 2*ob_s), mb_s);
		wlr_scene_node_set_position(&c->middle_border[1]->node, ob_s, MAX(0, gh - ob_s - mb_s));
		wlr_scene_rect_set_size(c->middle_border[2], mb_s, MAX(0, gh - body_y - 2*ob_s));
		wlr_scene_node_set_position(&c->middle_border[2]->node, ob_s, body_y + ob_s);
		wlr_scene_rect_set_size(c->middle_border[3], mb_s, MAX(1, gh - body_y - 2*ob_s));
		wlr_scene_node_set_position(&c->middle_border[3]->node, MAX(0, gw - ob_s - mb_s), body_y + ob_s);
	}

	wlr_scene_rect_set_size(c->outer_border[0], gw, ob_s);
	wlr_scene_node_set_position(&c->outer_border[0]->node, 0, body_y);
	wlr_scene_rect_set_size(c->outer_border[1], gw, ob_s);
	wlr_scene_node_set_position(&c->outer_border[1]->node, 0, MAX(0, gh - ob_s));
	wlr_scene_rect_set_size(c->outer_border[2], ob_s, MAX(0, gh - body_y - 2*ob_s));
	wlr_scene_node_set_position(&c->outer_border[2]->node, 0, body_y + ob_s);
	wlr_scene_rect_set_size(c->outer_border[3], ob_s, MAX(1, gh - body_y - 2*ob_s));
	wlr_scene_node_set_position(&c->outer_border[3]->node, MAX(0, gw - ob_s), body_y + ob_s);

	titlebar_layout(c, s, bw_pos);

	/* touch dest_size only when zoom isnt 1 to avoid glitch in gpu apps */
	if (fabs(s - 1.0) >= 1e-9)
		wlr_scene_node_for_each_buffer(&c->scene->node, zoom_scale_buffers, c);
}

void
zoom_apply(Monitor *m)
{
	Client *c;
	PopupZoomData *pzd;

	wl_list_for_each(c, &clients, link) {
		if (c->mon == m && client_surface(c)->mapped)
			zoom_update_scene_client(c);
	}

	wl_list_for_each(pzd, &popup_zoom_list, link) {
		if (pzd->client && pzd->client->mon == m)
			popup_zoom_commit(&pzd->commit, NULL);
	}

	/* zoom */
	if (m->zoom_popups_dirty && m->zoom_anim_t >= 1.0) {
		double inv_s = 1.0 / m->zoom_scale;
		double vis_x = -m->zoom_pan_x * inv_s;
		double vis_y = -m->zoom_pan_y * inv_s;
		double vis_w = (double)m->m.width  * inv_s;
		double vis_h = (double)m->m.height * inv_s;
		wl_list_for_each(pzd, &popup_zoom_list, link) {
			Client *pc;
			struct wlr_box pbox;
			if (!pzd->client || pzd->client->mon != m)
				continue;
			pc = pzd->client;
			pbox.x      = (int)llround(vis_x) - pc->geom.x;
			pbox.y      = (int)llround(vis_y) - pc->geom.y;
			pbox.width  = MAX(1, (int)llround(vis_w));
			pbox.height = MAX(1, (int)llround(vis_h));
			wlr_xdg_popup_unconstrain_from_box(pzd->popup, &pbox);
		}
		m->zoom_popups_dirty = 0;
	}
	/* zoom end */
}

void
zoom_frame(Monitor *m)
{
	double t, u, target_s, end_pan_x, end_pan_y;
	double bx1, by1, bx2, by2;
	double cx, bx, ax, cy, by, ay, s;
	int i;

	if (m->zoom_anim_t >= 1.0)
		return;

	sscanf(zoombezier, "%lf,%lf,%lf,%lf", &bx1, &by1, &bx2, &by2);

	target_s  = m->zoom_target;
	end_pan_x = m->zoom_anchor_fx - m->zoom_anchor_lx * target_s;
	end_pan_y = m->zoom_anchor_fy - m->zoom_anchor_ly * target_s;

	/* zoom */
	m->zoom_anim_t += 1.0 / (zoomduration *
		((double)m->wlr_output->current_mode->refresh / 1000.0));
	/* zoom end */
	if (m->zoom_anim_t > 1.0)
		m->zoom_anim_t = 1.0;

	t = m->zoom_anim_t;

	cx = 3.0 * bx1;
	bx = 3.0 * (bx2 - bx1) - cx;
	ax = 1.0 - cx - bx;
	cy = 3.0 * by1;
	by = 3.0 * (by2 - by1) - cy;
	ay = 1.0 - cy - by;

	s = t;
	for (i = 0; i < 8; i++) {
		double xs  = ((ax * s + bx) * s + cx) * s;
		double dxs = (3.0 * ax * s + 2.0 * bx) * s + cx;
		if (fabs(dxs) < 1e-9) break;
		s -= (xs - t) / dxs;
		if (s < 0.0) s = 0.0;
		if (s > 1.0) s = 1.0;
	}
	u = ((ay * s + by) * s + cy) * s;

	if (m->zoom_anim_t >= 1.0) {
		m->zoom_scale = target_s;
		m->zoom_pan_x = end_pan_x;
		m->zoom_pan_y = end_pan_y;
	} else {
		m->zoom_scale = m->zoom_start_scale + (target_s  - m->zoom_start_scale) * u;
		m->zoom_pan_x = m->zoom_start_pan_x + (end_pan_x - m->zoom_start_pan_x) * u;
		m->zoom_pan_y = m->zoom_start_pan_y + (end_pan_y - m->zoom_start_pan_y) * u;
	}

	zoom_apply(m);

	if (m->zoom_anim_t < 1.0)
		wlr_output_schedule_frame(m->wlr_output);
}

void
zoom(const Arg *arg)
{
	double old_s, delta, new_s, fx, fy;
	if (!selmon)
		return;

	old_s = selmon->zoom_scale;
	delta = arg ? arg->f : 0.0;
	new_s = old_s + delta;

	/* zoomoverview() may leave the scale below ZOOMMIN: zooming in from
	 * there is allowed, zooming further out is a no-op */
	if (new_s < ZOOMMIN)
		new_s = (old_s < ZOOMMIN) ? (delta > 0.0 ? new_s : old_s) : ZOOMMIN;
	if (new_s > ZOOMMAX) new_s = ZOOMMAX;

	fx = selmon->w.x + selmon->w.width  / 2.0;
	fy = selmon->w.y + selmon->w.height / 2.0;

	selmon->zoom_anchor_fx = fx;
	selmon->zoom_anchor_fy = fy;
	selmon->zoom_anchor_lx = (fx - selmon->zoom_pan_x) / old_s;
	selmon->zoom_anchor_ly = (fy - selmon->zoom_pan_y) / old_s;
	selmon->zoom_target    = new_s;

	if (!animatezoom) {
		selmon->zoom_scale = new_s;
		selmon->zoom_pan_x = fx - selmon->zoom_anchor_lx * new_s;
		selmon->zoom_pan_y = fy - selmon->zoom_anchor_ly * new_s;
		/* zoom */
		selmon->zoom_anim_t = 1.0;
		selmon->zoom_popups_dirty = 1;
		/* zoom end */
		zoom_apply(selmon);
	} else {
		selmon->zoom_start_scale = old_s;
		selmon->zoom_start_pan_x = selmon->zoom_pan_x;
		selmon->zoom_start_pan_y = selmon->zoom_pan_y;
		/* zoom */
		selmon->zoom_anim_t = 0.0;
		selmon->zoom_popups_dirty = 1;
		/* zoom end */
		wlr_output_schedule_frame(selmon->wlr_output);
	}
}

void
zoomreset(const Arg *arg)
{
	double old_s, fx, fy;

	if (!selmon)
		return;

	old_s = selmon->zoom_scale;
	fx = selmon->w.x + selmon->w.width  / 2.0;
	fy = selmon->w.y + selmon->w.height / 2.0;

	selmon->zoom_anchor_fx = fx;
	selmon->zoom_anchor_fy = fy;
	selmon->zoom_anchor_lx = (fx - selmon->zoom_pan_x) / old_s;
	selmon->zoom_anchor_ly = (fy - selmon->zoom_pan_y) / old_s;
	selmon->zoom_target    = 1.0;

	if (!animatezoom) {
		selmon->zoom_scale = 1.0;
		selmon->zoom_pan_x = fx - selmon->zoom_anchor_lx * 1.0;
		selmon->zoom_pan_y = fy - selmon->zoom_anchor_ly * 1.0;
		/* zoom */
		selmon->zoom_anim_t = 1.0;
		selmon->zoom_popups_dirty = 1;
		/* zoom end */
		zoom_apply(selmon);
	} else {
		selmon->zoom_start_scale = old_s;
		selmon->zoom_start_pan_x = selmon->zoom_pan_x;
		selmon->zoom_start_pan_y = selmon->zoom_pan_y;
		/* zoom */
		selmon->zoom_anim_t = 0.0;
		selmon->zoom_popups_dirty = 1;
		/* zoom end */
		wlr_output_schedule_frame(selmon->wlr_output);
	}
}

/* Starts a zoom to `target` (animated unless animatezoom is off) that ends
 * with canvas point (lx, ly) -- in window/geom space -- at screen (fx, fy). */
void
zoom_to_anchor(Monitor *m, double target, double fx, double fy,
		double lx, double ly)
{
	m->zoom_anchor_fx = fx;
	m->zoom_anchor_fy = fy;
	m->zoom_anchor_lx = lx;
	m->zoom_anchor_ly = ly;
	m->zoom_target    = target;

	if (!animatezoom) {
		m->zoom_scale = target;
		m->zoom_pan_x = fx - lx * target;
		m->zoom_pan_y = fy - ly * target;
		m->zoom_anim_t = 1.0;
		m->zoom_popups_dirty = 1;
		zoom_apply(m);
	} else {
		m->zoom_start_scale = m->zoom_scale;
		m->zoom_start_pan_x = m->zoom_pan_x;
		m->zoom_start_pan_y = m->zoom_pan_y;
		m->zoom_anim_t = 0.0;
		m->zoom_popups_dirty = 1;
		wlr_output_schedule_frame(m->wlr_output);
	}
}

#ifndef OVERVIEW_MARGIN
#define OVERVIEW_MARGIN 60 /* px kept free around the windows */
#endif
#ifndef OVERVIEW_ZOOMMIN
#define OVERVIEW_ZOOMMIN 0.02 /* hard floor; ignores ZOOMMIN */
#endif

/* Zooms out (never in past ZOOMMAX) and pans so that every visible
 * window of the current tag fits on screen. Ignores ZOOMMIN, otherwise
 * windows far apart on the infinite canvas could not all be shown. */
void
zoomoverview(const Arg *arg)
{
	Monitor *m = selmon;
	Client *c;
	double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
	double availw, availh, s, fx, fy;
	int n = 0;

	if (!m || !m->wlr_output)
		return;

	wl_list_for_each(c, &clients, link) {
		if (!VISIBLEON(c, m) || client_is_unmanaged(c) || c->isfullscreen
				|| !client_surface(c)->mapped)
			continue;
		if (!n) {
			x1 = c->geom.x;
			y1 = c->geom.y;
			x2 = c->geom.x + c->geom.width;
			y2 = c->geom.y + c->geom.height;
		} else {
			x1 = MIN(x1, c->geom.x);
			y1 = MIN(y1, c->geom.y);
			x2 = MAX(x2, c->geom.x + c->geom.width);
			y2 = MAX(y2, c->geom.y + c->geom.height);
		}
		n++;
	}
	if (!n)
		return;

	anim_cancel(m); /* a running pan would move the windows under us */

	availw = MAX(1.0, (double)m->w.width  - 2.0 * OVERVIEW_MARGIN);
	availh = MAX(1.0, (double)m->w.height - 2.0 * OVERVIEW_MARGIN);
	s = MIN(availw / MAX(1.0, x2 - x1), availh / MAX(1.0, y2 - y1));
	if (s > ZOOMMAX) s = ZOOMMAX;
	if (s < OVERVIEW_ZOOMMIN) s = OVERVIEW_ZOOMMIN;

	fx = m->w.x + m->w.width  / 2.0;
	fy = m->w.y + m->w.height / 2.0;

	/* The rest of the code (centerwindow, bringintoview, focusdir, ...) works
	 * in geom space and assumes zoom_pan == f * (1 - zoom_scale), i.e. the
	 * zoom is always anchored at the screen center, which stays at geom
	 * (fx, fy).  So don't center the windows through zoom_pan: shift the
	 * canvas to put the bounding box on that point, and zoom around it. */
	canvas_pan_request(m, (int)llround(fx - (x1 + x2) / 2.0),
			(int)llround(fy - (y1 + y2) / 2.0));
	zoom_to_anchor(m, s, fx, fy, fx, fy);
}

/* zoom end */

void
spawnregion_update_rect(void)
{
	int x, y, w, h;
	x = (int)MIN(spawnregion_x1, spawnregion_x2);
	y = (int)MIN(spawnregion_y1, spawnregion_y2);
	w = (int)fabs(spawnregion_x2 - spawnregion_x1);
	h = (int)fabs(spawnregion_y2 - spawnregion_y1);
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	if (SPAWNREGION_STYLE == 2) {
		int ob = (int)spawnregion_outerborderpx;
		int ib = (int)spawnregion_innerborderpx;
		int side_h = MAX(0, h - 2 * ib);
		int i;
		if (!spawnregion_border[0]) return;
		for (i = 0; i < 8; i++)
			wlr_scene_node_set_enabled(&spawnregion_border[i]->node, 1);
		wlr_scene_node_set_position(&spawnregion_border[0]->node, x - ob, y - ob);
		wlr_scene_rect_set_size(spawnregion_border[0], w + 2 * ob, ob);
		wlr_scene_node_set_position(&spawnregion_border[1]->node, x - ob, y + h);
		wlr_scene_rect_set_size(spawnregion_border[1], w + 2 * ob, ob);
		wlr_scene_node_set_position(&spawnregion_border[2]->node, x - ob, y);
		wlr_scene_rect_set_size(spawnregion_border[2], ob, h);
		wlr_scene_node_set_position(&spawnregion_border[3]->node, x + w, y);
		wlr_scene_rect_set_size(spawnregion_border[3], ob, h);
		wlr_scene_node_set_position(&spawnregion_border[4]->node, x, y);
		wlr_scene_rect_set_size(spawnregion_border[4], w, ib);
		wlr_scene_node_set_position(&spawnregion_border[5]->node, x, y + h - ib);
		wlr_scene_rect_set_size(spawnregion_border[5], w, ib);
		wlr_scene_node_set_position(&spawnregion_border[6]->node, x, y + ib);
		wlr_scene_rect_set_size(spawnregion_border[6], ib, side_h);
		wlr_scene_node_set_position(&spawnregion_border[7]->node, x + w - ib, y + ib);
		wlr_scene_rect_set_size(spawnregion_border[7], ib, side_h);
	} else {
		if (!spawnregion_rect)
			return;
		wlr_scene_node_set_position(&spawnregion_rect->node, x, y);
		wlr_scene_rect_set_size(spawnregion_rect, w, h);
	}
}

static void
spawnregion_hide_overlay(void)
{
	int was_dragging = cursor_mode == CurSpawnRegion;

	if (spawnregion_rect)
		wlr_scene_node_set_enabled(&spawnregion_rect->node, 0);
	if (SPAWNREGION_STYLE == 2) {
		int i;
		for (i = 0; i < 8; i++)
			if (spawnregion_border[i])
				wlr_scene_node_set_enabled(&spawnregion_border[i]->node, 0);
	}

	if (spawnregion_active || was_dragging) {
		spawnregion_active = 0;
		if (was_dragging)
			cursor_mode = CurNormal;
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	}
}

/* Abandon region selection without resizing the waiting window: show it where
 * it is and clear the overlay/cursor state. */
void
spawnregion_cancel(void)
{
	spawnregion_hide_overlay();
	has_pending_spawn_geo = 0;
	if (waiting_geo_client) {
		wlr_scene_node_set_enabled(&waiting_geo_client->scene->node, 1);
		focusclient(waiting_geo_client, 1);
		focus_hold = waiting_geo_client;
		waiting_geo_client = NULL;
	}
}

void
spawnregion_finish(void)
{
	int x, y, w, h;

	spawnregion_hide_overlay();

	/* zoom */
	if (selmon) {
		double s = selmon->zoom_scale;
		if (fabs(s) >= 1e-9 && fabs(s - 1.0) >= 1e-9) {
			double lx1 = (spawnregion_x1 - selmon->zoom_pan_x) / s;
			double ly1 = (spawnregion_y1 - selmon->zoom_pan_y) / s;
			double lx2 = (spawnregion_x2 - selmon->zoom_pan_x) / s;
			double ly2 = (spawnregion_y2 - selmon->zoom_pan_y) / s;
			x = (int)MIN(lx1, lx2);
			y = (int)MIN(ly1, ly2);
			w = (int)fabs(lx2 - lx1);
			h = (int)fabs(ly2 - ly1);
			goto coords_done;
		}
	}
	/* zoom end */
	x = (int)MIN(spawnregion_x1, spawnregion_x2);
	y = (int)MIN(spawnregion_y1, spawnregion_y2);
	w = (int)fabs(spawnregion_x2 - spawnregion_x1);
	h = (int)fabs(spawnregion_y2 - spawnregion_y1);
	/* zoom */
coords_done:
	/* zoom end */

	if (w < 10 || h < 10) {
		if (waiting_geo_client) {
			wlr_scene_node_set_enabled(&waiting_geo_client->scene->node, 1);
			focusclient(waiting_geo_client, 1);
			focus_hold = waiting_geo_client;
			waiting_geo_client = NULL;
		}
		return;
	}

	pending_spawn_geo.x      = x;
	pending_spawn_geo.y      = y;
	pending_spawn_geo.width  = w;
	pending_spawn_geo.height = h;
	has_pending_spawn_geo    = 1;

	if (waiting_geo_client) {
		if (selmon)
			waiting_geo_client->tags = selmon->tagset[selmon->seltags];
		resize(waiting_geo_client, pending_spawn_geo, 0);
		wlr_scene_node_set_enabled(&waiting_geo_client->scene->node, 1);
		focusclient(waiting_geo_client, 1);
		focus_hold = waiting_geo_client;

		waiting_geo_client = NULL;
		has_pending_spawn_geo = 0;
	}
}

void
spawnregion(const Arg *arg)
{
	if (!selmon)
		return;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
  if (!waiting_geo_client)
    return;

	spawnregion_active = 1;
	has_pending_spawn_geo = 0;
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "crosshair");
}

/* spawnregion_end */

/* 
  gaps are from this patch:
  https://codeberg.org/dwl/dwl-patches/src/branch/main/patches/genericgaps/genericgaps-0.7.patch
*/

/* tablet-input is from this patch: 
   https://codeberg.org/dwl/dwl-patches/src/branch/main/patches/tablet-input/tablet-input-0.8.patch 
*/

void
createtablet(struct wlr_input_device *device)
{
	if (!tablet) {
		struct libinput_device *device_handle = NULL;
		if (!wlr_input_device_is_libinput(device) ||
				!(device_handle = wlr_libinput_get_device_handle(device)))
			return;
		tablet = wlr_tablet_create(tablet_mgr, seat, device);
		wl_signal_add(&tablet->wlr_device->events.destroy, &tablet_device_destroy);
		if (libinput_device_config_send_events_get_modes(device_handle)) {
			libinput_device_config_send_events_set_mode(device_handle, send_events_mode);
			wlr_cursor_attach_input_device(cursor, device);
		}
	} else if (device == tablet->wlr_device) {
		wlr_log(WLR_ERROR, "createtablet: duplicate device");
	} else {
		wlr_log(WLR_ERROR, "createtablet: already have one tablet");
	}
}

void
destroytablet(struct wl_listener *listener, void *data)
{
	wl_list_remove(&tablet_device_destroy.link);
	wlr_cursor_detach_input_device(cursor, tablet->wlr_device);
	tablet = NULL;
}

void
destroytabletpad(struct wl_listener *listener, void *data)
{
	wl_list_remove(&tablet_pad_button.link);
	wl_list_remove(&tablet_pad_destroy.link);
	tablet_pad = NULL;
}

void
destroytabletsurfacenotify(struct wl_listener *listener, void *data)
{
	if (tablet_curr_surface)
		wl_list_remove(&destroy_tablet_surface_listener.link);
	tablet_curr_surface = NULL;
}

void
destroytablettool(struct wl_listener *listener, void *data)
{
	destroytabletsurfacenotify(NULL, NULL);
	tablet_tool = NULL;
}

void
tabletapplymap(double x, double y, struct wlr_input_device *dev)
{
	Client *p;
	struct wlr_box geom = {0};
	if (tabletmaptosurface && tablet_curr_surface) {
		toplevel_from_wlr_surface(tablet_curr_surface, &p, NULL);
		if (p) {
			for (; client_get_parent(p); p = client_get_parent(p));
			geom.x = p->geom.x + p->bw;
			geom.y = p->geom.y + p->bw + p->th;
			geom.width = p->geom.width - 2 * p->bw;
			geom.height = p->geom.height - 2 * p->bw - p->th;
			wlr_cursor_map_input_to_region(cursor, dev, &geom);
		}
	}
	wlr_cursor_map_input_to_output(cursor, dev, selmon->wlr_output);
}

void
tabletpadbutton(struct wl_listener *listener, void *data)
{
    struct wlr_tablet_pad_button_event *event = data;
    const TabletPadButton *pb;
    size_t pi;

    for (pi = 0; pi < config.ntabletpadbuttons; pi++) {
        pb = &tabletpadbuttons[pi];
        if (event->button == pb->button
                && event->state == pb->state
                && pb->func) {
            pb->func(&pb->arg);
        }
    }

    if (tablet_pad)
        wlr_tablet_v2_tablet_pad_notify_button(tablet_pad,
            event->button, event->time_msec,
            (enum zwp_tablet_pad_v2_button_state)event->state);
}

void
tablettoolmotion(struct wlr_tablet_v2_tablet_tool *tool, bool change_x, bool change_y,
		double x, double y, double dx, double dy)
{
	struct wlr_surface *surface = NULL;
	double sx, sy;

	if (!change_x && !change_y)
		return;

	tabletapplymap(x, y, tablet->wlr_device);

	x = (MAX(tablet_area[0], MIN(tablet_area[0] + tablet_area[2], x)) - tablet_area[0]) / tablet_area[2];
	y = (MAX(tablet_area[1], MIN(tablet_area[1] + tablet_area[3], y)) - tablet_area[1]) / tablet_area[3];


	// TODO: apply constraints
	switch (tablet_tool->wlr_tool->type) {
	case WLR_TABLET_TOOL_TYPE_LENS:
	case WLR_TABLET_TOOL_TYPE_MOUSE:
		wlr_cursor_move(cursor, tablet->wlr_device, dx, dy);
		break;
	default:
		wlr_cursor_warp_absolute(cursor, tablet->wlr_device, change_x ? x : NAN, change_y ? y : NAN);
		break;
	}

	motionnotify(0, NULL, 0, 0, 0, 0);

	xytonode(cursor->x, cursor->y, &surface, NULL, NULL, &sx, &sy);
	if (surface && !wlr_surface_accepts_tablet_v2(surface, tablet))
		surface = NULL;
	if (menu_is_open()) /* the pen clicks the menu through buttonpress() */
		surface = NULL;

	if (surface != tablet_curr_surface) {
		if (tablet_curr_surface) {
			// TODO: wait until all buttons released before leaving
			if (tablet_tool)
				wlr_tablet_v2_tablet_tool_notify_proximity_out(tablet_tool);
			if (tablet_pad)
				wlr_tablet_v2_tablet_pad_notify_leave(tablet_pad, tablet_curr_surface);
			wl_list_remove(&destroy_tablet_surface_listener.link);
		}
		if (surface) {
			if (tablet_pad)
				wlr_tablet_v2_tablet_pad_notify_enter(tablet_pad, tablet, surface);
			if (tablet_tool)
				wlr_tablet_v2_tablet_tool_notify_proximity_in(tablet_tool, tablet, surface);
			wl_signal_add(&surface->events.destroy, &destroy_tablet_surface_listener);
		}
		tablet_curr_surface = surface;
	}

	if (surface)
		wlr_tablet_v2_tablet_tool_notify_motion(tablet_tool, sx, sy);
}

void
tablettoolproximity(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_proximity_event *event = data;
	struct wlr_tablet_tool *tool = event->tool;

	if (!tablet_tool) {
		tablet_tool = wlr_tablet_tool_create(tablet_mgr, seat, tool);
		wl_signal_add(&tablet_tool->wlr_tool->events.destroy, &tablet_tool_destroy);
		wl_signal_add(&tablet_tool->events.set_cursor, &request_cursor);
	}

	switch (event->state) {
	case WLR_TABLET_TOOL_PROXIMITY_OUT:
		wlr_tablet_v2_tablet_tool_notify_proximity_out(tablet_tool);
		destroytabletsurfacenotify(NULL, NULL);
		break;
	case WLR_TABLET_TOOL_PROXIMITY_IN:
		tablettoolmotion(tablet_tool, true, true, event->x, event->y, 0, 0);
		break;
	}
}

double tilt_x = 0;
double tilt_y = 0;

void
tablettoolaxis(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_axis_event *event = data;

	tablettoolmotion(tablet_tool,
		event->updated_axes & WLR_TABLET_TOOL_AXIS_X,
		event->updated_axes & WLR_TABLET_TOOL_AXIS_Y,
		event->x, event->y, event->dx, event->dy);

	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE)
		wlr_tablet_v2_tablet_tool_notify_pressure(tablet_tool, event->pressure);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE)
		wlr_tablet_v2_tablet_tool_notify_distance(tablet_tool, event->distance);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_TILT_X)
		tilt_x = event->tilt_x;
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_TILT_Y)
		tilt_y = event->tilt_y;
	if (event->updated_axes & (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y))
		wlr_tablet_v2_tablet_tool_notify_tilt(tablet_tool, tilt_x, tilt_y);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_ROTATION)
		wlr_tablet_v2_tablet_tool_notify_rotation(tablet_tool, event->rotation);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_SLIDER)
		wlr_tablet_v2_tablet_tool_notify_slider(tablet_tool, event->slider);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL)
		wlr_tablet_v2_tablet_tool_notify_wheel(tablet_tool, event->wheel_delta, 0);
}

void
tablettoolbutton(struct wl_listener *listener, void *data)
{
    struct wlr_tablet_tool_button_event *event = data;
    const TabletButton *tb;
    size_t ti;

    for (ti = 0; ti < config.ntabletbuttons; ti++) {
        tb = &tabletbuttons[ti];
        if (event->button == tb->button
                && event->state == tb->state
                && tb->func) {
            tb->func(&tb->arg);
        }
    }

    wlr_tablet_v2_tablet_tool_notify_button(tablet_tool, event->button,
        (enum zwp_tablet_pad_v2_button_state)event->state);
}

void
tablettooltip(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_tip_event *event = data;

	if (!tablet_curr_surface) {
		struct wlr_pointer_button_event fakeptrbtnevent = {
			.button = BTN_LEFT,
			.state = event->state == WLR_TABLET_TOOL_TIP_UP ?
				WL_POINTER_BUTTON_STATE_RELEASED : WL_POINTER_BUTTON_STATE_PRESSED,
			.time_msec = event->time_msec,
		};
		buttonpress(NULL, (void *)&fakeptrbtnevent);
	}

	if (event->state == WLR_TABLET_TOOL_TIP_UP) {
		wlr_tablet_v2_tablet_tool_notify_up(tablet_tool);
		return;
	}

	wlr_tablet_v2_tablet_tool_notify_down(tablet_tool);
	wlr_tablet_tool_v2_start_implicit_grab(tablet_tool);
}

/* tablet-input end */
int
main(int argc, char *argv[])
{
	char *startup_cmd = NULL;
	int c, debug = 0;

	while ((c = getopt(argc, argv, "s:hdv")) != -1) {
		if (c == 's')
			startup_cmd = optarg;
		else if (c == 'd')
			debug = 1;
		else if (c == 'v')
			die("loom " VERSION);
		else
			goto usage;
	}
	if (optind < argc)
		goto usage;

	/* Wayland requires XDG_RUNTIME_DIR for creating its communications socket */
	if (!getenv("XDG_RUNTIME_DIR"))
		die("XDG_RUNTIME_DIR must be set");

	config_set_actions(actions, LENGTH(actions));
	config_init(NULL);
	if (debug) {
		log_level = WLR_DEBUG;
		log_debug_forced = 1;
	}

	setup();
	run(startup_cmd);
	cleanup();
	return EXIT_SUCCESS;

usage:
	die("Usage: %s [-v] [-d] [-s startup command]", argv[0]);
}
