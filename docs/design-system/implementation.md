# GTK 3 implementation

The main window and forms are in `src/time-window.c` and `src/time-form.c`.
Styles load from `data/time-style.css`. The package installs 11 sizes of
the current application icon and 72 tray animation PNGs in `hicolor`.

The desktop app has three sections: timers, stopwatches, and alarms.
The timers view uses one scroll area and shows its scrollbar on overflow.
The saved timers list sits below the running cards. In timers and alarms,
the scroll area uses the full available height. Reserve space for the Add
bar after the last row. The bar follows a short list or pins to the bottom
for a long list. It matches the visible list width. A gradient is pinned
above the bar. A blank spacer of the same height scrolls after the last row
so that the gradient lies entirely over the background at the bottom.
Account for the bar and gradient when scrolling a focused item into view.
The normal window's background follows the bottom corner radius. Use the
[tokens](tokens.json) for visual values and the [screen contracts](patterns.md)
for behavior. The palette selected in Settings immediately applies to the
window, its controls, and application dialogs. Native file dialogs keep
the system theme.

The list, row buttons, and card buttons keep their positions when a ⋯ menu
opens or dismisses with Escape or an outside click. This includes partially
visible buttons at the edge of the list. Focus returns to ⋯. When focused
through keyboard navigation, scroll the list if needed to show the focus
outline.

The width available to the main content determines its column and row
layout. The header also measures the space requested by its controls and
the full tab labels to decide whether the tabs fit on the upper row.
Recheck the header after GTK allocates sizes so changes in text or window
controls can move the tabs even when the window width stays the same.
The main surface event allows layout selection before a width reduction.
After GTK allocates sizes, refine the layout with the actual width.
A newly selected tab uses the current window dimensions, including
after maximizing and restoring. The visible tab determines the page
stack's minimum width. Opening a menu on Wayland preserves the header and
button layout selected before opening.

## Expired timer feedback

Every expired timer keeps its warm surface, steady outline, and green Done button until acknowledgment. With animations enabled, GTK draws a 12 px halo around the card at up to 35% opacity. It rises over 480 ms with an ease-in curve, fades linearly until 1500 ms, and pauses for 300 ms. At the peak, the button starts five damped oscillations up to 4 px over 300 ms. The halo and button share a frame clock and an 1800 ms cycle. The halo holds peak brightness until the first button offset is drawn.

Done uses a pointing-hand cursor. Acknowledgment stops the signal immediately, returns the cursor to normal, and shows Completed. The confirmation check mark appears over 140 ms. The card stays opaque for 250 ms and fades out by 700 ms. With system animations disabled, the card and button stay still, the check mark appears immediately, and the card is removed after the same confirmation interval.

## Time and storage

Each timer run stores a snapshot and its own ID. A legacy snapshot ID also
becomes its configuration ID. Resuming preserves the original start time
and excludes the pause from elapsed time. Stopwatches have separate storage
and stay out of D-Bus results. Relative intervals use Linux `CLOCK_BOOTTIME`,
which includes suspend. Restarting the process within the same boot
preserves the monotonic deadline. After reboot, restore remaining time
using Unix time. Alarms follow the local calendar. A delivered event is
separate from the future schedule. Store the time zone used to calculate
the deadline. Recalculate the next occurrence after a time zone change
even after an app restart. When the date moves backward, an acknowledged
event from another calendar day does not affect the next occurrence.
Persist delivered date and time combinations even if the date moved back
while the app was closed. During repeat editing, the next alarm caption
and saved deadline use the same prior-delivery check.

A snooze stores its own boot clock deadline, boot ID, and wall deadline for reboot recovery. For the legacy snooze format, turn the old timestamp into a snooze and recalculate the calendar deadline from the saved rule. The old forced-enable flag can prevent recovery of the original switch setting. A one-time schedule that already fired stays disabled in that case.

Mouse wheel and vertical gestures over time inputs change only the
pointed-at field. Scrolling up increments and down decrements. Clamp to the
field range without carrying to adjacent digits. The rest of the form
scrolls normally. With large text, scroll the entire form if an input
cannot fit between the heading and action bar. After relayout, keep visible
focus on the active control. Settings scrolls descriptions and fields
while keeping Done available. The invisible area around a schedule switch
expands its hit target to 36 × 36 logical px. A press starting in that area
cancels if released outside it. The thumb retains native GTK horizontal
dragging. Draw the outer focus outline around the track.

The app reads `alarm-clock-applet/interface-language` from the user
configuration directory before starting GTK. `system` uses the session
environment. `en` and `ru` set the translation language, while calendar
formats follow the session settings.

Migration reads existing GSettings entries by their original IDs. Sound
and launch flags are independent. Preserve both stored values and derive
initial enablement from legacy `notify-type`. Reconstruct a running
timer's snapshot using its old deadline. Store active runs separately from
saved presets after migration. Background mode, bulk indicator commands,
and the D-Bus name are preserved. Quit in the tray menu cancels open forms
and ends the background process.
Timer run snapshots include sound selections. An empty primary signal path
means Blip for timers or Soft chime for alarms. The old bundled
`time-signal.wav` path also maps to the default. If Done sound is enabled and
its path is empty, play Standard.
Send a notification if the main window is hidden, minimized, or inactive.
Supply the full installed app PNG path to the notification service,
including for per-user installs. Use asynchronous calls on the session bus. Give GetCapabilities one second and send without Open if that call fails. Attempt Notify once per event with a five-second timeout. Open shows the corresponding event, or its section if the event has closed. Clear notification ID associations when the service owner changes and cancel outstanding calls on quit. A failed delivery leaves the event in the app and indicator. Event frames from 16 × 16 through 64 × 64 are installed
in `hicolor`. AppIndicator supplies the installed icon directory and updates
the frame name every 50 ms. Panels may coalesce updates and display only
some frames. The elapsed or countdown value uses the native AppIndicator
text label.
The Alarm Clock GNOME Shell 42 extension makes the label pulse in Ubuntu
AppIndicators and adds a compact running timer section to its native menu.
The per-user update command installs the matching extension under the GNOME
Shell directory without changing whether it is enabled. New files load
after signing out and back in.
[Extension installation](../../README.md#timers-in-the-gnome-shell-42-panel)

While the menu is open, the extension fetches a snapshot from the
application, preserves focus while time updates, and shows a scrollable
list. A click opens the card by run ID. If the run has disappeared, open
Timers. The list has a separate D-Bus method. The `GetActiveTimers` contract
stays intact.
Panels that support text labels show a steady value when the extension is
disabled or unavailable. With multiple unacknowledged timers, the label
shows time since the earliest expiry. Acknowledging or snoozing the last
expired timer restores the normal countdown label when enabled. Time since
expiry is available independently of that setting. The non-StatusNotifier
fallback icon and standard Plasma panel do not expose the Ayatana label
extension.

The indicator's Open action presents the main window. In GNOME Wayland,
AppIndicators can send the menu click without an event timestamp. In that
case, use the time when the app receives the click for GTK's focus request.
Show a hidden window before requesting focus so the request also applies
when reopening it.

Persist event transitions in a profile-local journal with atomic, durable writes and a single background writer. Keep timer and alarm definitions in GSettings. Replay journal entries only against matching generations before checking deadlines. Closing or deleting an event records its new state. Retry a failed write after one second with exponential backoff capped at 30 seconds, and show and log the reason without event names or commands in the log. Rewrites do not repeat local effects. Launch an external application only after the event and its attempt marker are durable. A crash after storing the marker can skip a launch. If every write fails before a crash, the local alert can recur on restart.

The build compiles translations from their PO files. To update the
translation template, run `cmake --build build --target pot`.

Run `ctest --output-on-failure` from the build directory. Model tests use a
temporary schema and memory-backed settings.

For manual verification, use the [acceptance scenarios](handoff.md#implementation-checks)
with an isolated GSettings profile and session bus. See the
[application README](../../README.md#build-and-install) for build commands.
