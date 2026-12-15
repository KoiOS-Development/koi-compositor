# koi-compositor

Koi OS's compositor settings: shadows, blur, transparency and fading for
every window, done by [picom](https://github.com/yshui/picom) (12+). A
settings window ("Compositor" in Settings) and a command. C, GTK 3,
libwnck, meson.

```sh
meson setup build --prefix ~/.local
meson install -C build
```

## Dependencies

Debian 13 package names. All at once:

```sh
sudo apt install meson ninja-build pkgconf gcc libgtk-3-dev libwnck-3-dev libx11-dev picom xfconf
```

To build:

| Package | Why |
| --- | --- |
| `meson`, `ninja-build` | the build system and the tool it runs |
| `pkgconf` | meson finds the libraries below through it |
| `gcc` | the C compiler |
| `libgtk-3-dev` | GTK 3, the toolkit of the settings window (`gtk+-3.0`) |
| `libwnck-3-dev` | `libwnck-3.0`: lists open windows' classes for the per-app rules ("Add App") |
| `libx11-dev` | `x11`: makes picom see the properties of windows already open when it starts (a picom 12.5 bug) |

To run:

| Package | Program | Why |
| --- | --- | --- |
| `picom` (12 or newer) | `picom` | does all the drawing; 12 for its window rules, which the config is made of |
| `xfconf` | `xfconf-query` | turns off xfwm4's own compositor, so only picom composites |
| `systemd` | `systemctl` | stops ShopnoOS's `shopno-picom.service` when it takes over |

Shadows and blur need an X11 session: picom is an X11 compositor.

## Use

Open **Compositor** and turn on the switch in its title bar: picom starts
now and with every session. Every change applies right away.

```
koi-compositor            the settings window
koi-compositor enable     start now and with every session
koi-compositor disable    stop now and don't start with the session
koi-compositor start      write the config and start picom (or reload it)
koi-compositor apply      write the config; reload picom if it runs and the config changed
koi-compositor stop       stop picom
koi-compositor status     what runs, and where the files are
koi-compositor config     print the picom.conf it writes
```

## Files

| Path | What |
| --- | --- |
| `~/.config/koi-compositor/settings.ini` | your choices (the window writes it; hand edits need `apply`) |
| `~/.config/koi-compositor/picom.conf` | written from the settings on every change: don't edit |
| `~/.config/autostart/org.koi.Compositor.autostart.desktop` | there while it's on: runs `koi-compositor start` |
| `$XDG_RUNTIME_DIR/koi-compositor.pid` | the running picom (picom writes it) |
| `~/.cache/koi-compositor/picom.log` | picom's log |

`settings.ini`:

| Group | Keys |
| --- | --- |
| `[general]` | `backend` (`glx`, `xrender`), `vsync` |
| `[shadows]` | `enabled`, `radius`, `opacity` (%), `offset-x`, `offset-y`, `menus` |
| `[blur]` | `enabled`, `strength` (1-10), `panel`, `menus`, `notifications`, `windows`, `koi` |
| `[opacity]` | `inactive` (%), `dim` (%), `menus` (%) |
| `[fading]` | `enabled`, `speed` (`fast`, `normal`, `slow`) |
| `[app <class>]` | `opacity` (%), `shadow`, `blur`: one group per app (window class) |

## What it replaces

Turning it on switches off xfwm4's own compositor, stops Shopno's
`shopno-picom.service` and any other picom, and hides the `picom.desktop`
and `shopno-picom.desktop` autostart entries (a `Hidden=true` copy in
`~/.config/autostart`). picom's `corner-radius` stays 0, except for the
corner rules below.

## Every toolkit

The user picks effects; `src/config.c` decides which windows get them
(picom 12 window rules, last match wins):

- GTK windows with client-side decorations (`_GTK_FRAME_EXTENTS`) draw
  their own shadow in a transparent margin: no picom shadow or blur.
- Firefox's translucent popups draw their own shadows.
- Menus, tooltips and notifications by window type (GTK, Qt, Electron
  and Xfce all set it); translucent ones (Kvantum, Nami) get blur.
- Panels: blur, no shadow. Desktop, drag icons, fullscreen: nothing, and
  fullscreen windows unredirect (games, video).
- Corners: if the xfwm4 theme has a `picom-rules.conf` (Nami writes
  one), its rules come in as they are: windows, menus, tooltips and
  notifications rounded, antialiased, to the theme's radii. Nami sees
  koi-compositor's picom running and draws its frames uncut for it (and
  1-bit cut again when it stops), and runs `koi-compositor apply` when
  the radius changes. Other themes: only windows that ask for no
  window-manager frame (`_MOTIF_WM_HINTS` decorations = 0: Zen and
  Firefox with their own title bar, Electron and Tauri apps) are
  rounded, to the GTK theme's `decoration` radius. Never maximized or
  fullscreen windows, nor GTK client-side decorated ones (GTK rounds
  them).
- Koi windows that want to look frosted (koi-launcher) set two
  properties on themselves: `_KOI_EFFECTS` = 1 (blur and shadow, the
  Blur → Launcher switch) and `_KOI_CORNER_RADIUS` = their frame's radius
  in px, read from their own CSS so it follows the theme; picom rounds
  the blur and shadow to it (one rule per radius, 1-32).
- Per-app rules (Apps section) come last.

## Code

| File | |
| --- | --- |
| `src/koi-compositor.h` | the declarations the files share (`Settings`, `AppRule`, ...) |
| `src/main.c` | the command |
| `src/settings.c` | `settings.ini` |
| `src/config.c` | settings → `picom.conf` |
| `src/picom.c` | start, reload (SIGUSR1), stop, take over, autostart |

picom 12.5 bugs worked around in `src/picom.c`: a reload (SIGUSR1)
sometimes crashes it at once (then it's started again; so reloads happen
only when the config changed, one `koi-compositor` at a time, under a
lock in `$XDG_RUNTIME_DIR`), and it ignores
the client-window properties its rules read (`NAME@`) on windows that
were open before it started or reloaded, so after each start and reload
those properties get a no-op change (empty append) to make picom read
them.
| `src/window.c` | the settings window |

## Testing in Xephyr

picom runs in Xephyr (`koi-compositor start` inside the preview), and
transparency, blur and the reload path show there. Shadows don't: Xephyr
renders them empty for ordinary (24-bit) windows and as solid rectangles
for ARGB ones, so check shadows on the real display.
