/* The settings window. Every change is saved and applied right away
 * (batched: a dragged slider reloads picom once it rests).
 *
 *   window.koi-compositor (the window manager's own title bar: no
 *   GtkHeaderBar, so it looks like every other Xfce settings dialog)
 *     infobar.error (when picom fails)
 *     scrolled > box.content
 *       list.card: "Compositor" row with the switch (on = running + starts
 *         with the session) and the status line under it
 *       sections: label.heading, list.card of rows (title, hint, control)
 *         Shadows, Blur, Transparency, Fading, Apps, Advanced
 *
 * Only GTK's standard colours and Nami's .card in the CSS, so it looks
 * right under any theme. */
namespace KoiCompositor {

int run_window (string[] args) {
    var app = new Gtk.Application ("org.koi.Compositor", ApplicationFlags.DEFAULT_FLAGS);
    app.startup.connect (() => {
        var css = new Gtk.CssProvider ();
        try {
            css.load_from_data (CSS);
        } catch (Error e) {
            warning ("window css: %s", e.message);
        }
        Gtk.StyleContext.add_provider_for_screen (Gdk.Screen.get_default (), css,
                                                  Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION);
    });
    app.activate.connect (() => {
        var win = app.active_window ?? new SettingsWindow (app);
        win.present ();
    });
    return app.run (args);
}

const string CSS = """
.koi-compositor .heading {
    font-weight: 600;
    margin: 6px 2px 0 2px;
}
.koi-compositor list.card {
    padding: 0;
}
.koi-compositor list.card > row {
    padding: 10px 14px;
    background: none;
}
.koi-compositor list.card > row:not(:last-child) {
    border-bottom: 1px solid alpha(@theme_fg_color, 0.08);
}
.koi-compositor .hint {
    opacity: 0.6;
    font-size: 0.9em;
}
.koi-compositor scale {
    min-width: 220px;
}
.koi-compositor .master-title {
    font-weight: 600;
}
""";

class SettingsWindow : Gtk.ApplicationWindow {
    private Settings settings;
    private bool loading = true;
    private uint apply_timer = 0;

    private Gtk.Switch master;
    private Gtk.Label status;
    private Gtk.InfoBar error_bar;
    private Gtk.Label error_label;
    private Gtk.ListBox apps_list;
    /* Rows to grey out when their section is off. */
    private GenericArray<Gtk.Widget> shadow_rows = new GenericArray<Gtk.Widget> ();
    private GenericArray<Gtk.Widget> blur_rows = new GenericArray<Gtk.Widget> ();
    private GenericArray<Gtk.Widget> fade_rows = new GenericArray<Gtk.Widget> ();
    private Gtk.Box content;

    public SettingsWindow (Gtk.Application app) {
        Object (application: app, title: "Compositor", default_width: 560, default_height: 720);
        settings = new Settings.load ();
        get_style_context ().add_class ("koi-compositor");
        icon_name = "preferences-desktop-effects";

        var outer = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
        error_bar = new Gtk.InfoBar ();
        error_bar.message_type = Gtk.MessageType.ERROR;
        error_bar.show_close_button = true;
        error_label = new Gtk.Label ("");
        error_label.wrap = true;
        error_label.xalign = 0;
        error_label.selectable = true;
        error_bar.get_content_area ().add (error_label);
        error_bar.response.connect (() => error_bar.hide ());
        error_bar.no_show_all = true;
        error_label.show ();
        outer.pack_start (error_bar, false, false, 0);

        var scroll = new Gtk.ScrolledWindow (null, null);
        scroll.hscrollbar_policy = Gtk.PolicyType.NEVER;
        content = new Gtk.Box (Gtk.Orientation.VERTICAL, 10);
        content.margin = 18;
        content.margin_top = 12;
        scroll.add (content);
        outer.pack_start (scroll, true, true, 0);
        add (outer);

        build_master ();

        build_shadows ();
        build_blur ();
        build_transparency ();
        build_fading ();
        build_apps ();
        build_advanced ();

        master.active = is_enabled () || running_pid () > 0;
        master.notify["active"].connect (toggle_master);
        outer.show_all ();
        update_sensitive ();
        update_status ();
        loading = false;
        /* picom started or stopped from elsewhere (the CLI). */
        Timeout.add_seconds (2, () => {
            update_status ();
            return Source.CONTINUE;
        });
    }

    /* ---- sections ---- */

    /* The on/off row: title, status line, switch. */
    private void build_master () {
        var list = new Gtk.ListBox ();
        list.selection_mode = Gtk.SelectionMode.NONE;
        list.get_style_context ().add_class ("card");
        content.pack_start (list, false, false, 0);

        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 16);
        var text = new Gtk.Box (Gtk.Orientation.VERTICAL, 2);
        text.valign = Gtk.Align.CENTER;
        var title = new Gtk.Label ("Compositor");
        title.xalign = 0;
        title.get_style_context ().add_class ("master-title");
        text.pack_start (title, false, false, 0);
        status = new Gtk.Label ("");
        status.xalign = 0;
        status.wrap = true;
        status.get_style_context ().add_class ("hint");
        text.pack_start (status, false, false, 0);
        box.pack_start (text, true, true, 0);
        master = new Gtk.Switch ();
        master.valign = Gtk.Align.CENTER;
        master.tooltip_text = "Run the compositor now and with every session";
        box.pack_end (master, false, false, 0);
        var row = new Gtk.ListBoxRow ();
        row.activatable = false;
        row.add (box);
        list.add (row);
    }

    private Gtk.ListBox section (string title) {
        var label = new Gtk.Label (title);
        label.xalign = 0;
        label.get_style_context ().add_class ("heading");
        content.pack_start (label, false, false, 0);
        var list = new Gtk.ListBox ();
        list.selection_mode = Gtk.SelectionMode.NONE;
        list.get_style_context ().add_class ("card");
        content.pack_start (list, false, false, 0);
        return list;
    }

    private Gtk.Widget row (Gtk.ListBox list, string title, string? hint, Gtk.Widget control) {
        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 16);
        var text = new Gtk.Box (Gtk.Orientation.VERTICAL, 2);
        text.valign = Gtk.Align.CENTER;
        var label = new Gtk.Label (title);
        label.xalign = 0;
        text.pack_start (label, false, false, 0);
        if (hint != null) {
            var h = new Gtk.Label (hint);
            h.xalign = 0;
            h.wrap = true;
            h.max_width_chars = 40;
            h.get_style_context ().add_class ("hint");
            text.pack_start (h, false, false, 0);
        }
        box.pack_start (text, true, true, 0);
        control.valign = Gtk.Align.CENTER;
        box.pack_end (control, false, false, 0);
        var r = new Gtk.ListBoxRow ();
        r.activatable = false;
        r.add (box);
        list.add (r);
        return r;
    }

    private delegate void SetBool (bool v);
    private delegate void SetInt (int v);

    private Gtk.Switch switch_for (bool value, owned SetBool set) {
        var sw = new Gtk.Switch ();
        sw.active = value;
        sw.notify["active"].connect (() => {
            set (sw.active);
            update_sensitive ();
            changed ();
        });
        return sw;
    }

    private Gtk.Scale scale_for (int value, int min, int max, string unit, owned SetInt set) {
        var scale = new Gtk.Scale.with_range (Gtk.Orientation.HORIZONTAL, min, max, 1);
        scale.digits = 0;
        scale.value_pos = Gtk.PositionType.RIGHT;
        scale.set_value (value);
        scale.format_value.connect ((v) => "%d%s".printf ((int) v, unit));
        scale.value_changed.connect (() => {
            set ((int) scale.get_value ());
            changed ();
        });
        return scale;
    }

    /* Linked toggle buttons, one active. */
    private Gtk.Box choices (string[] values, string[] labels, string current, owned SetString set) {
        var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
        box.get_style_context ().add_class ("linked");
        Gtk.RadioButton? group = null;
        for (int i = 0; i < values.length; i++) {
            var b = new Gtk.RadioButton.with_label_from_widget (group, labels[i]);
            b.set_mode (false);
            b.active = values[i] == current;
            var v = values[i];
            b.toggled.connect (() => {
                if (b.active) {
                    set (v);
                    changed ();
                }
            });
            group = b;
            box.pack_start (b, false, false, 0);
        }
        return box;
    }

    private delegate void SetString (string v);

    private void build_shadows () {
        var list = section ("Shadows");
        row (list, "Window shadows", "A soft shadow under windows, menus and notifications",
             switch_for (settings.shadows, (v) => settings.shadows = v));
        shadow_rows.add (row (list, "Size", null,
            scale_for (settings.shadow_radius, 2, 48, " px", (v) => settings.shadow_radius = v)));
        shadow_rows.add (row (list, "Darkness", null,
            scale_for (settings.shadow_opacity, 5, 80, "%", (v) => settings.shadow_opacity = v)));
        shadow_rows.add (row (list, "Drop", "How far the shadow falls below the window",
            scale_for (settings.shadow_offset_y, 0, 24, " px", (v) => settings.shadow_offset_y = v)));
        shadow_rows.add (row (list, "Menus and tooltips", null,
            switch_for (settings.menu_shadows, (v) => settings.menu_shadows = v)));
    }

    private void build_blur () {
        var list = section ("Blur");
        row (list, "Blur behind translucent windows", "Only shows where a window lets the background through",
             switch_for (settings.blur, (v) => settings.blur = v));
        blur_rows.add (row (list, "Strength", null,
            scale_for (settings.blur_strength, 1, 10, "", (v) => settings.blur_strength = v)));
        blur_rows.add (row (list, "Panels", null,
            switch_for (settings.blur_panel, (v) => settings.blur_panel = v)));
        blur_rows.add (row (list, "Menus and tooltips", null,
            switch_for (settings.blur_menus, (v) => settings.blur_menus = v)));
        blur_rows.add (row (list, "Notifications", null,
            switch_for (settings.blur_notifications, (v) => settings.blur_notifications = v)));
        blur_rows.add (row (list, "App windows", "Terminals and Qt apps with see-through backgrounds",
            switch_for (settings.blur_windows, (v) => settings.blur_windows = v)));
        blur_rows.add (row (list, "Launcher", "Frosted glass behind the Koi launcher",
            switch_for (settings.blur_koi, (v) => settings.blur_koi = v)));
    }

    private void build_transparency () {
        var list = section ("Transparency");
        row (list, "Inactive windows", "Windows you're not using",
             scale_for (settings.inactive_opacity, 50, 100, "%", (v) => settings.inactive_opacity = v));
        row (list, "Dim inactive windows", null,
             scale_for (settings.inactive_dim, 0, 50, "%", (v) => settings.inactive_dim = v));
        row (list, "Menus", null,
             scale_for (settings.menu_opacity, 50, 100, "%", (v) => settings.menu_opacity = v));
    }

    private void build_fading () {
        var list = section ("Fading");
        row (list, "Fade windows in and out", null,
             switch_for (settings.fading, (v) => settings.fading = v));
        fade_rows.add (row (list, "Speed", null,
            choices ({ "fast", "normal", "slow" }, { "Fast", "Normal", "Slow" }, settings.fade_speed,
                     (v) => settings.fade_speed = v)));
    }

    private void build_advanced () {
        var list = section ("Advanced");
        row (list, "Renderer", "OpenGL is faster and blurs better; XRender works everywhere",
             choices ({ "glx", "xrender" }, { "OpenGL", "XRender" }, settings.backend,
                      (v) => settings.backend = v));
        row (list, "VSync", "Stops tearing; turn off if windows lag",
             switch_for (settings.vsync, (v) => settings.vsync = v));
    }

    /* ---- apps ---- */

    private void build_apps () {
        var label = new Gtk.Label ("Apps");
        label.xalign = 0;
        label.get_style_context ().add_class ("heading");
        var add = new Gtk.MenuButton ();
        add.label = "Add App";
        add.halign = Gtk.Align.END;
        add.relief = Gtk.ReliefStyle.NONE;
        add.popover = new Gtk.Popover (add);
        add.toggled.connect (() => {
            if (add.active)
                fill_add_popover (add.popover);
        });
        var head = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
        head.pack_start (label, true, true, 0);
        head.pack_end (add, false, false, 0);
        content.pack_start (head, false, false, 0);

        apps_list = new Gtk.ListBox ();
        apps_list.selection_mode = Gtk.SelectionMode.NONE;
        apps_list.get_style_context ().add_class ("card");
        var empty = new Gtk.Label ("Own transparency, shadow and blur for an app");
        empty.get_style_context ().add_class ("hint");
        empty.margin = 14;
        empty.show ();
        apps_list.set_placeholder (empty);
        content.pack_start (apps_list, false, false, 0);
        foreach (var rule in settings.apps.data)
            add_app_row (rule);
    }

    private void add_app_row (AppRule rule) {
        var controls = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 8);
        var opacity = scale_for (rule.opacity, 30, 100, "%", (v) => rule.opacity = v);
        opacity.get_style_context ().add_class ("app-opacity");
        opacity.set_size_request (150, -1);
        opacity.tooltip_text = "Transparency";
        controls.pack_start (opacity, false, false, 0);
        var shadow = new Gtk.CheckButton.with_label ("Shadow");
        shadow.active = rule.shadow;
        shadow.toggled.connect (() => { rule.shadow = shadow.active; changed (); });
        controls.pack_start (shadow, false, false, 0);
        var blur = new Gtk.CheckButton.with_label ("Blur");
        blur.active = rule.blur;
        blur.toggled.connect (() => { rule.blur = blur.active; changed (); });
        controls.pack_start (blur, false, false, 0);
        var remove = new Gtk.Button.from_icon_name ("edit-delete-symbolic", Gtk.IconSize.BUTTON);
        remove.relief = Gtk.ReliefStyle.NONE;
        remove.tooltip_text = "Remove";
        controls.pack_start (remove, false, false, 0);

        var r = row (apps_list, rule.window_class, null, controls);
        remove.clicked.connect (() => {
            settings.remove_app (rule);
            r.destroy ();
            changed ();
        });
        r.show_all ();
    }

    /* Open windows' classes, plus an entry for any class. */
    private void fill_add_popover (Gtk.Popover pop) {
        var old = pop.get_child ();
        if (old != null)
            old.destroy ();
        var box = new Gtk.Box (Gtk.Orientation.VERTICAL, 2);
        box.margin = 6;
        var title = new Gtk.Label ("Open windows");
        title.xalign = 0;
        title.get_style_context ().add_class ("hint");
        title.margin = 4;
        box.pack_start (title, false, false, 0);

        var seen = new GenericSet<string> (str_hash, str_equal);
        var screen = Wnck.Screen.get_default ();
        if (screen != null) {
            screen.force_update ();
            foreach (var w in screen.get_windows ()) {
                if (w.is_skip_tasklist ())
                    continue;
                var cls = w.get_class_group_name ();
                if (cls == null || cls == "" || seen.contains (cls) || settings.find_app (cls) != null)
                    continue;
                seen.add (cls);
                var item = new Gtk.ModelButton ();
                item.text = "%s  —  %s".printf (cls, w.get_name ());
                item.clicked.connect (() => add_app (cls));
                box.pack_start (item, false, false, 0);
            }
        }
        if (seen.length == 0) {
            var none = new Gtk.Label ("No other windows open");
            none.margin = 4;
            box.pack_start (none, false, false, 0);
        }
        box.pack_start (new Gtk.Separator (Gtk.Orientation.HORIZONTAL), false, false, 4);
        var entry = new Gtk.Entry ();
        entry.placeholder_text = "Window class, e.g. Alacritty";
        entry.activate.connect (() => {
            var cls = entry.text.strip ();
            if (cls != "" && settings.find_app (cls) == null) {
                add_app (cls);
                pop.popdown ();
            }
        });
        box.pack_start (entry, false, false, 0);
        box.show_all ();
        pop.add (box);
    }

    private void add_app (string window_class) {
        var rule = new AppRule (window_class);
        rule.opacity = 95;
        settings.apps.add (rule);
        add_app_row (rule);
        changed ();
    }

    /* ---- state ---- */

    private void update_sensitive () {
        foreach (var r in shadow_rows.data)
            r.sensitive = settings.shadows;
        foreach (var r in blur_rows.data)
            r.sensitive = settings.blur;
        foreach (var r in fade_rows.data)
            r.sensitive = settings.fading;
    }

    private void update_status () {
        var pid = running_pid ();
        if (pid > 0)
            status.label = "Running with %s · picom".printf (settings.backend == "glx" ? "OpenGL" : "XRender");
        else if (Gdk.Screen.get_default ().is_composited ())
            status.label = "Off · another compositor is running; turning this on replaces it";
        else
            status.label = "Off · windows have no shadows, blur or transparency";
        if (!loading && master.active != (pid > 0) && apply_timer == 0 && !starting) {
            loading = true;
            master.active = pid > 0 || is_enabled ();
            loading = false;
        }
    }

    private bool starting = false;

    private void toggle_master () {
        if (loading)
            return;
        try {
            set_enabled (master.active);
            if (master.active) {
                starting = true;
                settings.save ();
                start_or_reload (settings);
                starting = false;
                error_bar.hide ();
            } else {
                stop ();
            }
        } catch (Error e) {
            starting = false;
            show_error (e.message);
            loading = true;
            master.active = false;
            loading = false;
            try {
                set_enabled (false);
            } catch (Error e2) {
            }
        }
        update_status ();
    }

    /* Something changed: save and apply once things rest. */
    private void changed () {
        if (loading)
            return;
        if (apply_timer != 0)
            Source.remove (apply_timer);
        apply_timer = Timeout.add (250, () => {
            apply_timer = 0;
            try {
                settings.save ();
                write_config (settings);
                if (running_pid () > 0)
                    start_or_reload (settings);
                error_bar.hide ();
            } catch (Error e) {
                show_error (e.message);
            }
            update_status ();
            return Source.REMOVE;
        });
    }

    private void show_error (string message) {
        error_label.label = message;
        error_bar.show ();
    }
}

}
