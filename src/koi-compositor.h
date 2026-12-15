/* koi-compositor: picom for Koi OS. Shared declarations. */
#pragma once

#include <glib.h>

/* ---- settings.c: ~/.config/koi-compositor/settings.ini ---- */

typedef struct {
    gchar *window_class;
    gint opacity;            /* % */
    gboolean shadow;
    gboolean blur;
} AppRule;

typedef struct {
    gchar *backend;          /* glx | xrender */
    gboolean vsync;

    gboolean shadows;
    gint shadow_radius;
    gint shadow_opacity;     /* % */
    gint shadow_offset_x;
    gint shadow_offset_y;
    gboolean menu_shadows;

    gboolean blur;
    gint blur_strength;      /* 1-10 */
    gboolean blur_panel;
    gboolean blur_menus;
    gboolean blur_notifications;
    gboolean blur_windows;
    gboolean blur_koi;

    gint inactive_opacity;   /* % */
    gint inactive_dim;       /* % */
    gint menu_opacity;       /* % */

    gboolean fading;
    gchar *fade_speed;       /* fast | normal | slow */

    GPtrArray *apps;         /* AppRule*, owned */
} Settings;

AppRule *app_rule_new (const gchar *window_class);
void app_rule_free (AppRule *rule);

gchar *settings_dir (void);
gchar *settings_path (void);
Settings *settings_load (void);
void settings_free (Settings *s);
gboolean settings_save (Settings *s, GError **error);
AppRule *settings_find_app (Settings *s, const gchar *window_class);
void settings_remove_app (Settings *s, AppRule *rule);  /* frees it */

/* ---- config.c: settings → picom.conf ---- */

gchar *pid_path (void);
gchar *config_path (void);
gchar *log_path (void);
gchar *build_config (Settings *s);
/* The client-window properties ("NAME@") the rules read; NULL-terminated. */
extern const gchar *const RULE_PROPERTIES[];
gboolean write_config (Settings *s, GError **error);
gboolean write_config_changed (Settings *s, gboolean *changed, GError **error);

/* ---- picom.c: running picom, autostart ---- */

gboolean is_enabled (void);
gint running_pid (void);
gboolean start_or_reload (Settings *s, GError **error);
gboolean apply_config (Settings *s, GError **error);
void stop_picom (void);
gboolean set_enabled (gboolean on, GError **error);
gchar *log_tail (gint lines);

/* ---- window.c: the settings window ---- */

int run_window (int argc, char **argv);
