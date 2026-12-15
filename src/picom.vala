/* Running picom: start, reload (SIGUSR1 re-reads the config), stop, and
 * the autostart entry that makes it start with the session.
 *
 * koi-compositor replaces every other compositor setup:
 *  - xfwm4's own compositor is switched off (two compositors can't run);
 *  - Shopno's shopno-picom.service is stopped, and its autostart entry and
 *    picom's stock one are hidden in ~/.config/autostart;
 *  - any other picom of this user is stopped.
 *
 * Ours is the picom whose pid is in $XDG_RUNTIME_DIR/koi-compositor.pid
 * (picom writes it, from write-pid-path in our config). */
namespace KoiCompositor {

public const string AUTOSTART_NAME = "org.koi.Compositor.autostart.desktop";
/* Autostart entries we take over (hidden while koi-compositor is on). */
const string[] OTHER_AUTOSTARTS = { "picom.desktop", "shopno-picom.desktop" };

public string autostart_path (string name = AUTOSTART_NAME) {
    return Path.build_filename (Environment.get_user_config_dir (), "autostart", name);
}

/* "Enabled" means: starts with the session. */
public bool is_enabled () {
    return FileUtils.test (autostart_path (), FileTest.EXISTS);
}

/* Our picom's pid, or 0. */
public int running_pid () {
    string text;
    try {
        if (!FileUtils.get_contents (pid_path (), out text))
            return 0;
    } catch (Error e) {
        return 0;
    }
    var pid = int.parse (text.strip ());
    return pid > 0 && is_picom (pid) ? pid : 0;
}

bool is_picom (int pid) {
    string comm;
    try {
        FileUtils.get_contents ("/proc/%d/comm".printf (pid), out comm);
    } catch (Error e) {
        return false;
    }
    return comm.strip () == "picom";
}

/* Other picom processes of this user (not ours). */
int[] other_picoms () {
    int[] pids = {};
    var ours = running_pid ();
    try {
        var proc = Dir.open ("/proc");
        string? name;
        while ((name = proc.read_name ()) != null) {
            var pid = int.parse (name);
            if (pid <= 0 || pid == ours || !is_picom (pid))
                continue;
            Posix.Stat st;
            if (Posix.stat ("/proc/" + name, out st) == 0 && st.st_uid == Posix.getuid ())
                pids += pid;
        }
    } catch (Error e) {
    }
    return pids;
}

/* Runs a program and waits; false if it's missing or fails. */
bool run (string[] argv, out string output = null) {
    output = "";
    try {
        int status;
        string err;
        Process.spawn_sync (null, argv, null, SpawnFlags.SEARCH_PATH, null,
                            out output, out err, out status);
        return Process.if_exited (status) && Process.exit_status (status) == 0;
    } catch (SpawnError e) {
        return false;
    }
}

/* Stops whatever else composites the screen. Returns what it did, for
 * the user. */
public string[] take_over () {
    string[] done = {};
    string value;
    if (run ({ "xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing" }, out value)
        && value.strip () == "true") {
        run ({ "xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing", "-s", "false" });
        done += "switched off xfwm4's compositor";
    }
    if (run ({ "systemctl", "--user", "is-active", "--quiet", "shopno-picom.service" })) {
        run ({ "systemctl", "--user", "stop", "shopno-picom.service" });
        done += "stopped shopno-picom.service";
    }
    foreach (var pid in other_picoms ()) {
        Posix.kill (pid, Posix.Signal.TERM);
        done += "stopped another picom (pid %d)".printf (pid);
    }
    return done;
}

/* Writes the config and starts picom, or makes the running one re-read
 * it. Throws with picom's last log lines if it doesn't come up. */
public void start_or_reload (Settings s) throws Error {
    write_config (s);
    var pid = running_pid ();
    if (pid > 0) {
        Posix.kill (pid, Posix.Signal.USR1);
        return;
    }
    take_over ();
    /* Another compositor may hold the screen for a moment after it's
     * stopped; picom gives up if so, hence the retries. */
    for (int attempt = 0; attempt < 3; attempt++) {
        FileUtils.remove (pid_path ());
        Pid child;
        Process.spawn_async (null, { "picom", "--config", config_path () }, null,
                             SpawnFlags.SEARCH_PATH | SpawnFlags.STDOUT_TO_DEV_NULL
                             | SpawnFlags.STDERR_TO_DEV_NULL | SpawnFlags.DO_NOT_REAP_CHILD,
                             () => Posix.setsid (), out child);
        /* Up when it has written its pid; down if it exited. */
        for (int i = 0; i < 30; i++) {
            Thread.usleep (100000);
            if (running_pid () > 0) {
                ChildWatch.add (child, (p, status) => Process.close_pid (p));
                return;
            }
            int status;
            if (Posix.waitpid (child, out status, Posix.WNOHANG) == child)
                break;
        }
        Thread.usleep (500000);
    }
    throw new IOError.FAILED ("picom didn't start. Its log (%s) ends with:\n%s",
                              log_path (), log_tail (8));
}

public void stop () {
    var pid = running_pid ();
    if (pid > 0)
        Posix.kill (pid, Posix.Signal.TERM);
    FileUtils.remove (pid_path ());
}

public void set_enabled (bool on) throws Error {
    var dir = Path.get_dirname (autostart_path ());
    DirUtils.create_with_parents (dir, 0755);
    if (on) {
        FileUtils.set_contents (autostart_path (), """[Desktop Entry]
Type=Application
Name=Koi Compositor
Comment=Shadows, blur and transparency (picom)
Exec=%s start
NoDisplay=true
X-GNOME-Autostart-Phase=Initialization
""".printf (Path.build_filename (BINDIR, "koi-compositor")));
        /* Hide the setups we replace, if the system has them. */
        foreach (var name in OTHER_AUTOSTARTS) {
            var system = false;
            foreach (var d in Environment.get_system_config_dirs ())
                system = system || FileUtils.test (Path.build_filename (d, "autostart", name), FileTest.EXISTS);
            if (system && !FileUtils.test (autostart_path (name), FileTest.EXISTS))
                FileUtils.set_contents (autostart_path (name),
                    "[Desktop Entry]\nType=Application\nName=%s\nHidden=true\n# Replaced by koi-compositor\n".printf (name));
        }
    } else {
        FileUtils.remove (autostart_path ());
    }
}

public string log_tail (int lines) {
    string text;
    try {
        FileUtils.get_contents (log_path (), out text);
    } catch (Error e) {
        return "(no log)";
    }
    var all = text.strip ().split ("\n");
    var from = int.max (0, all.length - lines);
    return string.joinv ("\n", all[from:all.length]);
}

}
