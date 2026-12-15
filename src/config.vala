/* Settings → picom.conf (picom 12, window rules).
 *
 * The user only picks effects; which windows get them is decided here, so
 * every toolkit looks right:
 *
 *  - GTK windows with client-side decorations (_GTK_FRAME_EXTENTS) draw
 *    their own shadow in a transparent margin: no picom shadow (it would
 *    sit around the margin) and no blur (it would fill the margin).
 *  - Firefox draws its own shadows on its translucent (ARGB) popups.
 *  - Menus, tooltips and notifications are found by window type, which
 *    GTK, Qt, Electron and Xfce all set; translucent ones (Kvantum, Nami)
 *    get the blur behind them.
 *  - Panels and docks: blur only, a shadow would fall on the windows.
 *  - The desktop, drag icons and fullscreen windows: no effects, and a
 *    fullscreen window (game, video) unredirects for speed.
 *  - Koi windows that want to look frosted (koi-launcher) set
 *    _KOI_EFFECTS = 1 and _KOI_CORNER_RADIUS = their frame's radius:
 *    blur and shadow, rounded to match. The radius comes from the window
 *    (so from the theme); picom can't copy a property into an option, so
 *    there's one rule per radius.
 *
 * Rules apply in order and the last match wins, so the specific cases
 * come after the general ones, and the user's app rules come last. */
namespace KoiCompositor {

public string pid_path () {
    return Path.build_filename (Environment.get_user_runtime_dir (), "koi-compositor.pid");
}

public string config_path () {
    return Path.build_filename (Settings.dir (), "picom.conf");
}

public string log_path () {
    return Path.build_filename (Environment.get_user_cache_dir (), "koi-compositor", "picom.log");
}

const string NORMAL = "(window_type = 'normal' || window_type = 'dialog' || window_type = 'utility' || window_type = 'toolbar' || window_type = 'splash')";
const string MENUS = "(window_type = 'popup_menu' || window_type = 'dropdown_menu' || window_type = 'menu' || window_type = 'combo')";
/* Largest _KOI_CORNER_RADIUS with a rule. */
const int MAX_KOI_RADIUS = 32;
const string NOTIFICATIONS = "(window_type = 'notification' || class_g = 'Xfce4-notifyd')";

/* 0.3 → "0.30" whatever the locale (picom wants a dot). */
string num (double v) {
    char[] buf = new char[double.DTOSTR_BUF_SIZE];
    return v.format (buf, "%.2f");
}

string quoted (string s) {
    return "\"" + s.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\"";
}

/* A condition string matching an X window class (instance or class). */
string class_match (string window_class) {
    var c = window_class.replace ("'", "\\'");
    return "class_g = '%s' || class_i = '%s'".printf (c, c);
}

public string build_config (Settings s) {
    var b = new StringBuilder ();
    b.append ("# Written by koi-compositor from %s.\n".printf (Settings.path ()));
    b.append ("# Don't edit: it's rewritten on every change. Use the Compositor\n");
    b.append ("# settings window or that file, then `koi-compositor apply`.\n\n");

    b.append ("backend = %s;\n".printf (quoted (s.backend)));
    b.append ("vsync = %s;\n".printf (s.vsync.to_string ()));
    b.append ("use-damage = true;\n");
    b.append ("detect-client-opacity = true;\n");
    b.append ("detect-transient = true;\n");
    b.append ("detect-client-leader = true;\n");
    b.append ("detect-rounded-corners = true;\n");
    b.append ("unredir-if-possible = true;\n");
    b.append ("write-pid-path = %s;\n".printf (quoted (pid_path ())));
    b.append ("log-file = %s;\n\n".printf (quoted (log_path ())));

    b.append ("shadow = %s;\n".printf (s.shadows.to_string ()));
    b.append ("shadow-radius = %d;\n".printf (s.shadow_radius));
    b.append ("shadow-opacity = %s;\n".printf (num (s.shadow_opacity / 100.0)));
    /* picom's offset is the shadow's corner relative to the window: a
     * shadow as wide as the blur, moved by the user's offset. */
    b.append ("shadow-offset-x = %d;\n".printf (s.shadow_offset_x - s.shadow_radius));
    b.append ("shadow-offset-y = %d;\n".printf (s.shadow_offset_y - s.shadow_radius));
    b.append ("shadow-color = \"#000000\";\n\n");

    if (s.backend == "glx") {
        b.append ("blur-method = \"dual_kawase\";\n");
        b.append ("blur-strength = %d;\n".printf (s.blur_strength));
    } else {
        /* The xrender backend has no dual_kawase. */
        b.append ("blur-method = \"gaussian\";\n");
        b.append ("blur-size = %d;\n".printf (s.blur_strength * 4 + 1));
        b.append ("blur-deviation = %s;\n".printf (num (s.blur_strength * 1.5)));
    }
    b.append ("blur-background = false;\n");
    b.append ("blur-background-fixed = true;\n\n");

    b.append ("fading = %s;\n".printf (s.fading.to_string ()));
    double step = s.fade_speed == "fast" ? 0.12 : s.fade_speed == "slow" ? 0.03 : 0.06;
    b.append ("fade-in-step = %s;\n".printf (num (step)));
    b.append ("fade-out-step = %s;\n".printf (num (step)));
    b.append ("fade-delta = 8;\n");
    b.append ("corner-radius = 0;\n\n");

    b.append ("rules = (\n");
    rule (b, NORMAL, "shadow = %s; blur-background = %s;".printf (
        s.shadows.to_string (), (s.blur && s.blur_windows).to_string ()));
    if (s.inactive_opacity < 100 || s.inactive_dim > 0) {
        var opts = new StringBuilder ();
        if (s.inactive_opacity < 100)
            opts.append ("opacity = %s; ".printf (num (s.inactive_opacity / 100.0)));
        if (s.inactive_dim > 0)
            opts.append ("dim = %s;".printf (num (s.inactive_dim / 100.0)));
        rule (b, NORMAL + " && !focused && !group_focused && !fullscreen", opts.str.strip ());
    }
    var menu_opts = "shadow = %s; blur-background = %s;".printf (
        (s.shadows && s.menu_shadows).to_string (), (s.blur && s.blur_menus).to_string ());
    if (s.menu_opacity < 100)
        menu_opts += " opacity = %s;".printf (num (s.menu_opacity / 100.0));
    rule (b, MENUS, menu_opts);
    rule (b, "window_type = 'tooltip'", "shadow = %s; blur-background = %s; full-shadow = false;".printf (
        (s.shadows && s.menu_shadows).to_string (), (s.blur && s.blur_menus).to_string ()));
    rule (b, NOTIFICATIONS, "shadow = %s; blur-background = %s;".printf (
        s.shadows.to_string (), (s.blur && s.blur_notifications).to_string ()));
    rule (b, "window_type = 'dock'", "shadow = false; blur-background = %s;".printf (
        (s.blur && s.blur_panel).to_string ()));
    rule (b, "window_type = 'desktop'", "shadow = false; blur-background = false; fade = false;");
    rule (b, "window_type = 'dnd'", "shadow = false; blur-background = false;");
    rule (b, "_GTK_FRAME_EXTENTS@", "shadow = false; blur-background = false;");
    rule (b, "class_g = 'firefox' && argb", "shadow = false;");
    rule (b, "_KOI_EFFECTS@ = 1", "shadow = %s; blur-background = %s; full-shadow = false;".printf (
        s.shadows.to_string (), (s.blur && s.blur_koi).to_string ()));
    for (int r = 1; r <= MAX_KOI_RADIUS; r++)
        b.append ("  { match = \"_KOI_CORNER_RADIUS@ = %d\"; corner-radius = %d; },\n".printf (r, r));
    rule (b, "fullscreen", "shadow = false; blur-background = false; opacity = 1; dim = 0;");

    foreach (var app in s.apps.data) {
        var opts = "shadow = %s; blur-background = %s;".printf (
            (s.shadows && app.shadow).to_string (), (s.blur && app.blur).to_string ());
        if (app.opacity < 100)
            opts += " opacity = %s;".printf (num (app.opacity / 100.0));
        rule (b, "(%s) && !fullscreen".printf (class_match (app.window_class)), opts);
    }
    b.append (");\n");
    return b.str;
}

void rule (StringBuilder b, string match, string options) {
    b.append ("  { match = %s;\n    %s },\n".printf (quoted (match), options));
}

/* Writes picom.conf; returns its path. */
public string write_config (Settings s) throws Error {
    DirUtils.create_with_parents (Settings.dir (), 0755);
    DirUtils.create_with_parents (Path.get_dirname (log_path ()), 0755);
    FileUtils.set_contents (config_path (), build_config (s));
    return config_path ();
}

}
