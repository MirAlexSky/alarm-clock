# Alarm Clock

Timers, stopwatches, and alarms for Linux. Alarm Clock runs in the background, sends desktop notifications, and is available from the system tray through AppIndicator.

- Run multiple timers at once, pause them, and resume them.
- Set alarms for a specific time and repeat them on selected weekdays.
- Choose an alert sound and a separate sound for acknowledging a completed timer.
- Read the status of active countdowns through the local D-Bus API.

## Build and install

On Debian and Ubuntu, install the build and audio playback dependencies.

```sh
sudo apt install build-essential cmake pkg-config gettext libglib2.0-dev \
  libgtk-3-dev libgstreamer1.0-dev libnotify-dev libayatana-appindicator3-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gnome-icon-theme perl gzip
```

Clone this fork, build the application, run the tests, and install it.

```sh
git clone https://github.com/MirAlexSky/alarm-clock.git
cd alarm-clock
mkdir -p build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release -DENABLE_GCONF_MIGRATION=OFF
cmake --build .
ctest --output-on-failure
sudo cmake --build . --target install
```

To migrate alarms from releases before 0.4.0, install the GConf development tools and `gconftool-2`, then configure the build with `-DENABLE_GCONF_MIGRATION=ON`.

### Update a per-user installation

If Alarm Clock is already installed in `~/.local/opt/alarm-clock-applet`, run this command from the repository root in your graphical session.

```sh
python3 scripts/update-user-installation.py
```

The script builds the application, runs the tests, backs up the previous build, and updates the GNOME extension. If Alarm Clock is running from that directory, the script shuts it down and starts the new version in the background. The installed extension keeps its enabled or disabled state.

## Run Alarm Clock

Open Alarm Clock from the application menu or run it from a terminal.

| Command | Action |
| --- | --- |
| `alarm-clock-applet` | Open the main window |
| `alarm-clock-applet --hidden` | Start in the background |
| `alarm-clock-applet --stop-all` | Stop ringing alerts |
| `alarm-clock-applet --snooze-all` | Snooze ringing alarms |

The **About** button next to **Settings** shows the version, license, credits, and a link to this fork's source code.

### Interface language

English is the source and fallback language. Alarm Clock follows the desktop session's language settings. In a Russian session, it uses Russian labels, notifications, and tray actions. Restart Alarm Clock, including its background process, after changing the session language.

### Timers in the GNOME Shell 42 panel

The optional extension shows running timers in the Ubuntu AppIndicators menu. Select a timer to open its card. After a timer ends, the indicator shows how much time has passed, for example `+00:05`. The tray menu uses the application's language, and GNOME lists the extension under its English name.

Enable Ubuntu AppIndicators and **Alarm Clock — Timers in the Tray** in the GNOME Extensions app. If the Alarm Clock extension is missing, run these commands from the repository root.

```sh
gnome-extensions pack data/gnome-shell/alarm-clock-tray@alarm-clock-applet.github.io
gnome-extensions install alarm-clock-tray@alarm-clock-applet.github.io.shell-extension.zip
```

After installing or updating the extension, sign out of GNOME and sign back in. You can also enable it from the terminal.

```sh
gnome-extensions enable alarm-clock-tray@alarm-clock-applet.github.io
```

## Local status API (D-Bus)

Run this command in the same user session as Alarm Clock.

```sh
gdbus call --session \
  --dest io.github.alarm-clock-applet \
  --object-path /io/github/alarm_clock_applet \
  --method io.github.alarm_clock_applet.TimerStatus.GetActiveTimers
```

The method returns an array of D-Bus dictionaries (`aa{sv}`) for running timers and enabled alarms scheduled to ring in the future. An empty array indicates that there are no active countdowns. Use the lowest `remaining_seconds` value to find the next alert.

| Field | D-Bus type | Meaning |
| --- | --- | --- |
| `id` | `i` | ID of the timer run or alarm entry |
| `name` | `s` | Name displayed in the app |
| `type` | `s` | `timer` for a timer or `clock` for an alarm |
| `elapsed_seconds` | `x` | Seconds elapsed since the countdown started |
| `remaining_seconds` | `x` | Seconds remaining before the alert |
| `total_seconds` | `x` | Total countdown duration in seconds |
| `started_at` | `x` | Countdown start time as a Unix timestamp in seconds |

A timer uses the name and duration captured when the run began. Resuming a paused timer preserves its ID and start time. `elapsed_seconds` counts only time spent running. For an older saved alarm whose start time is unknown, `started_at`, `elapsed_seconds`, and `total_seconds` become available after the alarm is next started or its schedule is recalculated.

## License

This fork is based on [Alarm Clock Applet](https://github.com/alarm-clock-applet/alarm-clock). See [AUTHORS](AUTHORS) for the list of contributors and [COPYING](COPYING) for the GPL-2.0-or-later license.
