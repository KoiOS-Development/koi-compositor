/* koi-compositor: picom for Koi OS.
 *
 *   koi-compositor            the settings window
 *   koi-compositor start      write the config and start picom (or reload it)
 *   koi-compositor apply      write the config; reload picom if it runs
 *   koi-compositor stop       stop picom
 *   koi-compositor enable     start now and with every session
 *   koi-compositor disable    stop now and no longer start
 *   koi-compositor status     what runs, and the config's path
 *   koi-compositor config     print the picom.conf it would write */
namespace KoiCompositor {

const string USAGE = """Usage: koi-compositor [COMMAND]

Shadows, blur, transparency and fading for every window (picom).
Without a command, opens the settings window.

Commands:
  start     write the config and start picom (reloads it if running)
  apply     write the config; reload picom if it's running
  stop      stop picom
  enable    start now and with every session
  disable   stop now and don't start with the session
  status    show what's running
  config    print the picom.conf koi-compositor writes
""";

int main (string[] args) {
    if (args.length < 2 || args[1] == "settings")
        return run_window (args.length < 2 ? args : args[0:1]);

    var s = new Settings.load ();
    try {
        switch (args[1]) {
        case "start":
            start_or_reload (s);
            print ("picom is running (pid %d)\n", running_pid ());
            return 0;
        case "apply":
            write_config (s);
            if (running_pid () > 0) {
                start_or_reload (s);
                print ("reloaded picom\n");
            } else {
                print ("wrote %s (picom isn't running)\n", config_path ());
            }
            return 0;
        case "stop":
            stop ();
            return 0;
        case "enable":
            set_enabled (true);
            start_or_reload (s);
            print ("picom is running and starts with the session\n");
            return 0;
        case "disable":
            set_enabled (false);
            stop ();
            print ("picom is stopped and won't start with the session\n");
            return 0;
        case "status":
            var pid = running_pid ();
            print ("picom:     %s\n", pid > 0 ? "running (pid %d)".printf (pid) : "not running");
            print ("autostart: %s\n", is_enabled () ? "yes" : "no");
            print ("settings:  %s\n", Settings.path ());
            print ("config:    %s\n", config_path ());
            print ("log:       %s\n", log_path ());
            return 0;
        case "config":
            print ("%s", build_config (s));
            return 0;
        case "-h":
        case "--help":
        case "help":
            print ("%s", USAGE);
            return 0;
        default:
            printerr ("koi-compositor: unknown command \"%s\"\n\n%s", args[1], USAGE);
            return 2;
        }
    } catch (Error e) {
        printerr ("koi-compositor: %s\n", e.message);
        return 1;
    }
}

}
