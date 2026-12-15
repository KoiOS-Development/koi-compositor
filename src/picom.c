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
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include "koi-compositor.h"

#define AUTOSTART_NAME "org.koi.Compositor.autostart.desktop"
/* Autostart entries we take over (hidden while koi-compositor is on). */
static const gchar *const OTHER_AUTOSTARTS[] = { "picom.desktop", "shopno-picom.desktop", NULL };

static gchar *
autostart_path (const gchar *name)
{
    return g_build_filename (g_get_user_config_dir (), "autostart", name, NULL);
}

/* "Enabled" means: starts with the session. */
gboolean
is_enabled (void)
{
    gchar *path = autostart_path (AUTOSTART_NAME);
    gboolean on = g_file_test (path, G_FILE_TEST_EXISTS);
    g_free (path);
    return on;
}

static gboolean
is_picom (gint pid)
{
    gchar *path = g_strdup_printf ("/proc/%d/comm", pid);
    gchar *comm = NULL;
    gboolean yes = g_file_get_contents (path, &comm, NULL, NULL)
                   && strcmp (g_strstrip (comm), "picom") == 0;
    g_free (comm);
    g_free (path);
    return yes;
}

/* Our picom's pid, or 0. */
gint
running_pid (void)
{
    gchar *path = pid_path ();
    gchar *text = NULL;
    gint pid = 0;
    if (g_file_get_contents (path, &text, NULL, NULL))
        pid = atoi (g_strstrip (text));
    g_free (text);
    g_free (path);
    return pid > 0 && is_picom (pid) ? pid : 0;
}

/* Other picom processes of this user (not ours). */
static GArray *
other_picoms (void)
{
    GArray *pids = g_array_new (FALSE, FALSE, sizeof (gint));
    gint ours = running_pid ();
    GDir *proc = g_dir_open ("/proc", 0, NULL);
    if (proc == NULL)
        return pids;
    const gchar *name;
    while ((name = g_dir_read_name (proc)) != NULL) {
        gint pid = atoi (name);
        if (pid <= 0 || pid == ours || !is_picom (pid))
            continue;
        gchar *path = g_build_filename ("/proc", name, NULL);
        struct stat st;
        if (stat (path, &st) == 0 && st.st_uid == getuid ())
            g_array_append_val (pids, pid);
        g_free (path);
    }
    g_dir_close (proc);
    return pids;
}

/* Runs a program and waits; FALSE if it's missing or fails. The output,
 * if asked for, is the program's stdout (free it). */
static gboolean
run (const gchar *const *argv, gchar **output)
{
    gchar *out = NULL;
    gint status = 0;
    gboolean ok = g_spawn_sync (NULL, (gchar **) argv, NULL, G_SPAWN_SEARCH_PATH
                                | G_SPAWN_STDERR_TO_DEV_NULL
                                | (output == NULL ? G_SPAWN_STDOUT_TO_DEV_NULL : 0),
                                NULL, NULL, output != NULL ? &out : NULL, NULL, &status, NULL)
                  && g_spawn_check_wait_status (status, NULL);
    if (output != NULL)
        *output = out != NULL ? out : g_strdup ("");
    return ok;
}

/* Stops whatever else composites the screen. */
static void
take_over (void)
{
    gchar *value = NULL;
    const gchar *query[] = { "xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing", NULL };
    if (run (query, &value) && strcmp (g_strstrip (value), "true") == 0) {
        const gchar *off[] = { "xfconf-query", "-c", "xfwm4", "-p", "/general/use_compositing",
                               "-s", "false", NULL };
        run (off, NULL);
    }
    g_free (value);

    const gchar *active[] = { "systemctl", "--user", "is-active", "--quiet", "shopno-picom.service", NULL };
    if (run (active, NULL)) {
        const gchar *halt[] = { "systemctl", "--user", "stop", "shopno-picom.service", NULL };
        run (halt, NULL);
    }

    GArray *pids = other_picoms ();
    for (guint i = 0; i < pids->len; i++)
        kill (g_array_index (pids, gint, i), SIGTERM);
    g_array_unref (pids);
}

static void
new_session (gpointer unused)
{
    setsid ();
}

static void
reap (GPid pid, gint status, gpointer unused)
{
    g_spawn_close_pid (pid);
}

/* Writes the config and starts picom, or makes the running one re-read
 * it. Fails with picom's last log lines if it doesn't come up. */
gboolean
start_or_reload (Settings *s, GError **error)
{
    if (!write_config (s, error))
        return FALSE;
    gint pid = running_pid ();
    if (pid > 0) {
        kill (pid, SIGUSR1);
        return TRUE;
    }
    take_over ();

    gchar *pidfile = pid_path ();
    gchar *config = config_path ();
    const gchar *argv[] = { "picom", "--config", config, NULL };
    gboolean up = FALSE;
    /* Another compositor may hold the screen for a moment after it's
     * stopped; picom gives up if so, hence the retries. */
    for (gint attempt = 0; attempt < 3 && !up; attempt++) {
        g_remove (pidfile);
        GPid child;
        if (!g_spawn_async (NULL, (gchar **) argv, NULL,
                            G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL
                            | G_SPAWN_STDERR_TO_DEV_NULL | G_SPAWN_DO_NOT_REAP_CHILD,
                            new_session, NULL, &child, error)) {
            g_free (pidfile);
            g_free (config);
            return FALSE;
        }
        /* Up when it has written its pid; down if it exited. */
        for (gint i = 0; i < 30; i++) {
            g_usleep (100000);
            if (running_pid () > 0) {
                g_child_watch_add (child, reap, NULL);
                up = TRUE;
                break;
            }
            gint status;
            if (waitpid (child, &status, WNOHANG) == child)
                break;
        }
        if (!up)
            g_usleep (500000);
    }
    g_free (pidfile);
    g_free (config);
    if (up)
        return TRUE;

    gchar *log = log_path ();
    gchar *tail = log_tail (8);
    g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED,
                 "picom didn't start. Its log (%s) ends with:\n%s", log, tail);
    g_free (tail);
    g_free (log);
    return FALSE;
}

void
stop_picom (void)
{
    gint pid = running_pid ();
    if (pid > 0)
        kill (pid, SIGTERM);
    gchar *path = pid_path ();
    g_remove (path);
    g_free (path);
}

gboolean
set_enabled (gboolean on, GError **error)
{
    gchar *path = autostart_path (AUTOSTART_NAME);
    gchar *dir = g_path_get_dirname (path);
    g_mkdir_with_parents (dir, 0755);
    g_free (dir);
    if (!on) {
        g_remove (path);
        g_free (path);
        return TRUE;
    }

    gchar *exec = g_build_filename (BINDIR, "koi-compositor", NULL);
    gchar *entry = g_strdup_printf ("[Desktop Entry]\n"
                                    "Type=Application\n"
                                    "Name=Koi Compositor\n"
                                    "Comment=Shadows, blur and transparency (picom)\n"
                                    "Exec=%s start\n"
                                    "NoDisplay=true\n"
                                    "X-GNOME-Autostart-Phase=Initialization\n", exec);
    gboolean ok = g_file_set_contents (path, entry, -1, error);
    g_free (entry);
    g_free (exec);
    g_free (path);
    if (!ok)
        return FALSE;

    /* Hide the setups we replace, if the system has them. */
    for (const gchar *const *name = OTHER_AUTOSTARTS; *name != NULL; name++) {
        gboolean system = FALSE;
        for (const gchar *const *d = g_get_system_config_dirs (); *d != NULL && !system; d++) {
            gchar *p = g_build_filename (*d, "autostart", *name, NULL);
            system = g_file_test (p, G_FILE_TEST_EXISTS);
            g_free (p);
        }
        gchar *mine = autostart_path (*name);
        if (system && !g_file_test (mine, G_FILE_TEST_EXISTS)) {
            gchar *hidden = g_strdup_printf ("[Desktop Entry]\nType=Application\nName=%s\n"
                                             "Hidden=true\n# Replaced by koi-compositor\n", *name);
            ok = g_file_set_contents (mine, hidden, -1, error);
            g_free (hidden);
        }
        g_free (mine);
        if (!ok)
            return FALSE;
    }
    return TRUE;
}

gchar *
log_tail (gint lines)
{
    gchar *path = log_path ();
    gchar *text = NULL;
    gboolean ok = g_file_get_contents (path, &text, NULL, NULL);
    g_free (path);
    if (!ok)
        return g_strdup ("(no log)");
    gchar **all = g_strsplit (g_strstrip (text), "\n", -1);
    guint n = g_strv_length (all);
    guint from = n > (guint) lines ? n - lines : 0;
    gchar *tail = g_strjoinv ("\n", all + from);
    g_strfreev (all);
    g_free (text);
    return tail;
}
