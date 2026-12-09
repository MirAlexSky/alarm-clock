<p align="center">
  <img src="data/icons/icons/hicolor/192x192/apps/io.github.alarm-clock-applet.png" width="72" height="72" alt="">
</p>

<h1 align="center">Alarm Clock</h1>

<p align="center"><strong>Timers, stopwatches, and alarms for your Linux desktop.</strong></p>

<p align="center">Time a focus session, keep track of a tea break, or set a reminder for the days you choose.</p>

<p align="center">
  <a href="#build-and-install"><strong>Build &amp; install</strong></a>
  ·
  <a href="#timers-in-the-gnome-shell-42-panel">GNOME&nbsp;tray</a>
  ·
  <a href="#local-status-api-d-bus">D&#8209;Bus&nbsp;API</a>
</p>

![The Timers tab in Alarm Clock with a focus session counting down, a paused tea timer, a finished stretch break, and saved timers below.](docs/screenshots/timers.png)

## Features

- **Save timers you use often.** Run several countdowns at once and pause or resume each one independently. A finished timer shows how long ago it ended.
- **Keep track of elapsed time.** Name your stopwatches, then start, pause, resume, or reset them as needed.
- **Make reminders part of your routine.** Set a one-time alarm or repeat it on selected days of the week.
- **Make alerts your own.** Timers play Blip by default when time runs out and play Standard once when you select **Done**. Choose either sound separately or turn it off.
- **Let it run in the background.** Get desktop notifications and reopen the window from a compatible AppIndicator tray.

## Build and install

**1. Install the dependencies** on Debian or Ubuntu.

```sh
sudo apt install git build-essential cmake pkg-config gettext libglib2.0-dev \
  libgtk-3-dev libgstreamer1.0-dev libnotify-dev libayatana-appindicator3-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gnome-icon-theme perl gzip
```

**2. Build and install** from this fork.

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

<details>
<summary>Migrate alarms from a release before 0.4.0</summary>

Install the GConf development tools and `gconftool-2`, then configure the build with `-DENABLE_GCONF_MIGRATION=ON`.

</details>

### Update a per-user installation

If Alarm Clock is already installed in `~/.local/opt/alarm-clock-applet`, run this command from the repository root in your graphical session.

```sh
python3 scripts/update-user-installation.py
```

The script builds the application, runs the tests, backs up the previous build, and updates the GNOME extension. If Alarm Clock is running from that directory, the script shuts it down and starts the new version in the background. The installed extension keeps its enabled or disabled state.

## Run Alarm Clock

Open **Alarm Clock** from your application menu. For your first countdown, select **Add timer**, enter a name and duration, then choose **Create timer**. Select **Start timer** next to the new entry under **My timers**.

Drag the handle beside a saved timer to move it above or below another timer, or use **Move up** and **Move down** in its menu. **My timers** remembers this order between sessions. **Running** puts expired timers first, oldest expiry first, followed by ticking timers in deadline order and then paused timers. Each new expiry stops the previous timer's signal and plays the new timer's sound if enabled. Each expired timer stays in **Running** until you select its **Done** button.

You can also control Alarm Clock from a terminal.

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

The optional extension shows running timers in the Ubuntu AppIndicators menu on GNOME Shell 42. Select a timer to open its card. After a timer ends, the indicator shows how much time has passed, for example `+00:05`. The tray menu uses the application's language, and GNOME lists the extension under its English name.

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

Use the local D-Bus API to read active countdowns from your own scripts. Run this command in the same user session as Alarm Clock.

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

## Project website

The GitHub Pages site lives in `docs/`. The English entry point is `docs/index.html` and the Russian entry point is `docs/ru/index.html`. Both use the same stylesheet and application screenshot.

To preview the site from the repository root, run `python3 -m http.server 8000 --directory docs` and open `http://localhost:8000/`.

To publish this fork's site, select **Deploy from a branch**, **`master`**, and **`/docs`** in GitHub Pages settings. See the [GitHub Pages publishing guide](https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site).

## Get involved

If Alarm Clock fits into your day, give it a star on GitHub to help others discover it. Fixes, translations, and other improvements are welcome as [pull requests](https://github.com/MirAlexSky/alarm-clock/pulls).

## License

This fork is based on [Alarm Clock Applet](https://github.com/alarm-clock-applet/alarm-clock). See [AUTHORS](AUTHORS) for the list of contributors and [COPYING](COPYING) for the GPL-2.0-or-later license.
