/* koi-compositor: picom for Koi OS.
 *
 *   koi-compositor            the settings window
 *   koi-compositor start      write the config and start picom (or reload it)
 *   koi-compositor apply      write the config; reload picom if it runs and the config changed
 *   koi-compositor stop       stop picom
 *   koi-compositor enable     start now and with every session
 *   koi-compositor disable    stop now and no longer start
 *   koi-compositor status     what runs, and the config's path
 *   koi-compositor config     print the picom.conf it would write */
#include <stdio.h>
#include <string.h>
#include "koi-compositor.h"

static const gchar *USAGE =
    "Usage: koi-compositor [COMMAND]\n"
    "\n"
    "Shadows, blur, transparency and fading for every window (picom).\n"
    "Without a command, opens the settings window.\n"
    "\n"
    "Commands:\n"
    "  start     write the config and start picom (reloads it if running)\n"
    "  apply     write the config; reload picom if it runs and it changed\n"
    "  stop      stop picom\n"
    "  enable    start now and with every session\n"
    "  disable   stop now and don't start with the session\n"
    "  status    show what's running\n"
    "  config    print the picom.conf koi-compositor writes\n";

static int
command (const gchar *cmd, Settings *s, GError **error)
{
    if (strcmp (cmd, "start") == 0) {
        if (!start_or_reload (s, error))
            return 1;
        g_print ("picom is running (pid %d)\n", running_pid ());
    } else if (strcmp (cmd, "apply") == 0) {
        gboolean running = running_pid () > 0;
        if (!apply_config (s, error))
            return 1;
        if (running) {
            g_print ("picom has the config\n");
        } else {
            gchar *path = config_path ();
            g_print ("wrote %s (picom isn't running)\n", path);
            g_free (path);
        }
    } else if (strcmp (cmd, "stop") == 0) {
        stop_picom ();
    } else if (strcmp (cmd, "enable") == 0) {
        if (!set_enabled (TRUE, error) || !start_or_reload (s, error))
            return 1;
        g_print ("picom is running and starts with the session\n");
    } else if (strcmp (cmd, "disable") == 0) {
        if (!set_enabled (FALSE, error))
            return 1;
        stop_picom ();
        g_print ("picom is stopped and won't start with the session\n");
    } else if (strcmp (cmd, "status") == 0) {
        gint pid = running_pid ();
        gchar *settings = settings_path (), *config = config_path (), *log = log_path ();
        if (pid > 0)
            g_print ("picom:     running (pid %d)\n", pid);
        else
            g_print ("picom:     not running\n");
        g_print ("autostart: %s\n", is_enabled () ? "yes" : "no");
        g_print ("settings:  %s\n", settings);
        g_print ("config:    %s\n", config);
        g_print ("log:       %s\n", log);
        g_free (settings);
        g_free (config);
        g_free (log);
    } else if (strcmp (cmd, "config") == 0) {
        gchar *text = build_config (s);
        g_print ("%s", text);
        g_free (text);
    } else if (strcmp (cmd, "-h") == 0 || strcmp (cmd, "--help") == 0 || strcmp (cmd, "help") == 0) {
        g_print ("%s", USAGE);
    } else {
        g_printerr ("koi-compositor: unknown command \"%s\"\n\n%s", cmd, USAGE);
        return 2;
    }
    return 0;
}

int
main (int argc, char **argv)
{
    if (argc < 2 || strcmp (argv[1], "settings") == 0)
        return run_window (argc < 2 ? argc : 1, argv);

    Settings *s = settings_load ();
    GError *error = NULL;
    int status = command (argv[1], s, &error);
    if (error != NULL) {
        g_printerr ("koi-compositor: %s\n", error->message);
        g_error_free (error);
    }
    settings_free (s);
    return status;
}
