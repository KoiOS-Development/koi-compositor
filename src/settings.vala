/* The user's choices, in ~/.config/koi-compositor/settings.ini:
 *
 *   [general]  backend = glx | xrender, vsync
 *   [shadows]  enabled, radius, opacity (%), offset-x, offset-y, menus
 *   [blur]     enabled, strength (1-10), panel, menus, notifications, windows,
 *              koi (the launcher and other Koi popups that ask for it)
 *   [opacity]  inactive (%), dim (%), menus (%)
 *   [fading]   enabled, speed = fast | normal | slow
 *   [app <class>]  opacity (%), shadow, blur: one group per app
 *
 * Missing keys take the defaults below, so a hand-edited file with only
 * a few keys works. Whether picom runs at all isn't here: it's the
 * autostart entry (see picom.vala). */
namespace KoiCompositor {

public class AppRule : Object {
    public string window_class;
    public int opacity = 100;
    public bool shadow = true;
    public bool blur = true;

    public AppRule (string window_class) {
        this.window_class = window_class;
    }
}

public class Settings : Object {
    public string backend = "glx";
    public bool vsync = true;

    public bool shadows = true;
    public int shadow_radius = 20;
    public int shadow_opacity = 55;
    public int shadow_offset_x = 0;
    public int shadow_offset_y = 6;
    public bool menu_shadows = true;

    public bool blur = true;
    public int blur_strength = 5;
    public bool blur_panel = true;
    public bool blur_menus = true;
    public bool blur_notifications = true;
    public bool blur_windows = true;
    public bool blur_koi = true;

    public int inactive_opacity = 100;
    public int inactive_dim = 0;
    public int menu_opacity = 100;

    public bool fading = true;
    public string fade_speed = "normal";

    public GenericArray<AppRule> apps = new GenericArray<AppRule> ();

    public static string dir () {
        return Path.build_filename (Environment.get_user_config_dir (), "koi-compositor");
    }

    public static string path () {
        return Path.build_filename (dir (), "settings.ini");
    }

    public Settings.load () {
        var file = new KeyFile ();
        try {
            file.load_from_file (path (), KeyFileFlags.NONE);
        } catch (Error e) {
            return;    /* no file yet: defaults */
        }
        backend = get_choice (file, "general", "backend", backend, { "glx", "xrender" });
        vsync = get_bool (file, "general", "vsync", vsync);

        shadows = get_bool (file, "shadows", "enabled", shadows);
        shadow_radius = get_int (file, "shadows", "radius", shadow_radius, 0, 60);
        shadow_opacity = get_int (file, "shadows", "opacity", shadow_opacity, 0, 100);
        shadow_offset_x = get_int (file, "shadows", "offset-x", shadow_offset_x, -40, 40);
        shadow_offset_y = get_int (file, "shadows", "offset-y", shadow_offset_y, -40, 40);
        menu_shadows = get_bool (file, "shadows", "menus", menu_shadows);

        blur = get_bool (file, "blur", "enabled", blur);
        blur_strength = get_int (file, "blur", "strength", blur_strength, 1, 10);
        blur_panel = get_bool (file, "blur", "panel", blur_panel);
        blur_menus = get_bool (file, "blur", "menus", blur_menus);
        blur_notifications = get_bool (file, "blur", "notifications", blur_notifications);
        blur_windows = get_bool (file, "blur", "windows", blur_windows);
        blur_koi = get_bool (file, "blur", "koi", blur_koi);

        inactive_opacity = get_int (file, "opacity", "inactive", inactive_opacity, 10, 100);
        inactive_dim = get_int (file, "opacity", "dim", inactive_dim, 0, 80);
        menu_opacity = get_int (file, "opacity", "menus", menu_opacity, 10, 100);

        fading = get_bool (file, "fading", "enabled", fading);
        fade_speed = get_choice (file, "fading", "speed", fade_speed, { "fast", "normal", "slow" });

        foreach (var group in file.get_groups ()) {
            if (!group.has_prefix ("app "))
                continue;
            var name = group.substring (4).strip ();
            if (name == "")
                continue;
            var rule = new AppRule (name);
            rule.opacity = get_int (file, group, "opacity", 100, 10, 100);
            rule.shadow = get_bool (file, group, "shadow", true);
            rule.blur = get_bool (file, group, "blur", true);
            apps.add (rule);
        }
    }

    public void save () throws Error {
        var file = new KeyFile ();
        file.set_comment (null, null,
            " koi-compositor settings. Edit here or with koi-compositor's window;\n" +
            " run `koi-compositor apply` after editing by hand.");
        file.set_string ("general", "backend", backend);
        file.set_boolean ("general", "vsync", vsync);

        file.set_boolean ("shadows", "enabled", shadows);
        file.set_integer ("shadows", "radius", shadow_radius);
        file.set_integer ("shadows", "opacity", shadow_opacity);
        file.set_integer ("shadows", "offset-x", shadow_offset_x);
        file.set_integer ("shadows", "offset-y", shadow_offset_y);
        file.set_boolean ("shadows", "menus", menu_shadows);

        file.set_boolean ("blur", "enabled", blur);
        file.set_integer ("blur", "strength", blur_strength);
        file.set_boolean ("blur", "panel", blur_panel);
        file.set_boolean ("blur", "menus", blur_menus);
        file.set_boolean ("blur", "notifications", blur_notifications);
        file.set_boolean ("blur", "windows", blur_windows);
        file.set_boolean ("blur", "koi", blur_koi);

        file.set_integer ("opacity", "inactive", inactive_opacity);
        file.set_integer ("opacity", "dim", inactive_dim);
        file.set_integer ("opacity", "menus", menu_opacity);

        file.set_boolean ("fading", "enabled", fading);
        file.set_string ("fading", "speed", fade_speed);

        foreach (var rule in apps.data) {
            var group = "app " + rule.window_class;
            file.set_integer (group, "opacity", rule.opacity);
            file.set_boolean (group, "shadow", rule.shadow);
            file.set_boolean (group, "blur", rule.blur);
        }

        DirUtils.create_with_parents (dir (), 0755);
        file.save_to_file (path ());
    }

    public AppRule? find_app (string window_class) {
        foreach (var rule in apps.data)
            if (rule.window_class == window_class)
                return rule;
        return null;
    }

    public void remove_app (AppRule rule) {
        apps.remove (rule);
    }

    /* ---- reading ---- */

    private static bool get_bool (KeyFile f, string group, string key, bool fallback) {
        try {
            return f.has_key (group, key) ? f.get_boolean (group, key) : fallback;
        } catch (Error e) {
            return fallback;
        }
    }

    private static int get_int (KeyFile f, string group, string key, int fallback, int min, int max) {
        try {
            return f.has_key (group, key) ? f.get_integer (group, key).clamp (min, max) : fallback;
        } catch (Error e) {
            return fallback;
        }
    }

    private static string get_choice (KeyFile f, string group, string key, string fallback,
                                      string[] choices) {
        try {
            if (!f.has_key (group, key))
                return fallback;
            var v = f.get_string (group, key).strip ();
            return v in choices ? v : fallback;
        } catch (Error e) {
            return fallback;
        }
    }
}

}
