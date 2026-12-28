/*
 * Compatibility names for the runtime configuration.
 *
 * These macros let the rest of eve keep using the old config.h names while
 * the values actually live in the global Config structure loaded from
 * config.lua.  This header is only included by eve.c; luaconfig.c works
 * with the structure directly.
 */
#ifndef EVE_CONFIGMACROS_H
#define EVE_CONFIGMACROS_H

#define tabletmaptosurface config.tabletmaptosurface
#define sloppyfocus config.sloppyfocus
#define bypass_surface_visibility config.bypass_surface_visibility

#define ZOOMMIN config.zoommin
#define ZOOMMAX config.zoommax
#define animatezoom config.animatezoom
#define zoomduration config.zoomduration
#define zoombezier config.zoombezier
#define movecanvasmouse_multiplier_is_affected_by_zoom \
	config.movecanvasmouse_multiplier_is_affected_by_zoom
#define ZOOM_IN_TOWARDS_CURSOR config.zoom_in_towards_cursor
#define ZOOM_OUT_TOWARDS_CURSOR config.zoom_out_towards_cursor

#define SPAWNREGION_STYLE config.spawnregion_style
#define SPAWNREGION_COLOR config.spawnregion_color
#define spawnregion_innerborderpx config.spawnregion_innerborderpx
#define spawnregion_outerborderpx config.spawnregion_outerborderpx
#define spawnregion_inner_border_color config.spawnregion_inner_border_color
#define spawnregion_outer_border_color config.spawnregion_outer_border_color

#define rootcolor config.rootcolor

#define innerborderpx config.innerborderpx
#define focused_inner_border_color config.focused_inner_border_color
#define urgent_inner_border_color config.urgent_inner_border_color
#define unfocused_inner_border_color config.unfocused_inner_border_color

#define middleborderpx config.middleborderpx
#define focused_middle_border_color config.focused_middle_border_color
#define urgent_middle_border_color config.urgent_middle_border_color
#define unfocused_middle_border_color config.unfocused_middle_border_color

#define outerborderpx config.outerborderpx
#define focused_outer_border_color config.focused_outer_border_color
#define urgent_outer_border_color config.urgent_outer_border_color
#define unfocused_outer_border_color config.unfocused_outer_border_color

#define titlebar_height config.titlebar_height
#define titlebar_padding config.titlebar_padding
#define titlebar_font config.titlebar_font
#define focused_titlebar_color config.focused_titlebar_color
#define unfocused_titlebar_color config.unfocused_titlebar_color
#define urgent_titlebar_color config.urgent_titlebar_color
#define focused_titlebar_text_color config.focused_titlebar_text_color
#define unfocused_titlebar_text_color config.unfocused_titlebar_text_color
#define urgent_titlebar_text_color config.urgent_titlebar_text_color

#define tablet_area config.tablet_area
#define TAGCOUNT config.tagcount
#define log_level config.log_level
#define CENTER_NEW_WINDOWS config.center_new_windows
#define SNAP_GAP config.snap_gap

#define rules config.rules
#define monrules config.monrules
#define xkb_rules config.xkb_rules
#define repeat_rate config.repeat_rate
#define repeat_delay config.repeat_delay

#define tap_to_click config.tap_to_click
#define tap_and_drag config.tap_and_drag
#define drag_lock config.drag_lock
#define natural_scrolling config.natural_scrolling
#define disable_while_typing config.disable_while_typing
#define left_handed config.left_handed
#define middle_button_emulation config.middle_button_emulation
#define scroll_method config.scroll_method
#define click_method config.click_method
#define send_events_mode config.send_events_mode
#define accel_profile config.accel_profile
#define accel_speed config.accel_speed
#define button_map config.button_map

#define MODKEY config.modkey
#define ALT_MODKEY config.alt_modkey

#define keys config.keys
#define buttons config.buttons
#define tabletbuttons config.tabletbuttons
#define tabletpadbuttons config.tabletpadbuttons

#endif /* EVE_CONFIGMACROS_H */
