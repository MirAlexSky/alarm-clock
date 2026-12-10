# Screens and transitions

[Contents](README.md) · [Components](components.md) · [Acceptance scenarios](handoff.md#implementation-checks)

## Header and navigation

The first window opens on Timers. The header stays in place across sections. The selected navigation button identifies the current section. Its contents start directly below navigation. Settings opens a dialog over the current screen. Closing it restores the section, scroll position, and focus. The information icon next to Settings opens About.

| Section | Content and create action |
| --- | --- |
| Timers | Running above My timers in a shared scroll area. Add timer follows the saved list |
| Stopwatches | Card grid. A plus card at the end creates a stopwatch |
| Alarms | Schedule list with current events. Add alarm follows the list |

Show a scrollbar when the list and Add button exceed the available height at the current width. On overflow, the button stays at the bottom of the work area and the scrollbar reaches its lower edge. A 12 px gradient is pinned above the button area and ends 3 px before the button. An empty 12 px spacer after the last row scrolls with the list. At the bottom, the entire gradient sits over the spacer and the last row is fully visible 15 px above the button. As the list scrolls up, the row enters the transparent edge of the gradient first. After a short list, the button follows with the same gap. The button edges align with the list in every state. The alarm schedule hint scrolls above the list. After creation, briefly highlight the new row and focus its primary action or schedule switch.

## Timers

My timers shows one row per saved configuration. A drag handle precedes the time, name, and metadata. The metadata includes the duration and configured expiry actions, such as “5 min · Sound,” plus the phase of a single active run or the count of concurrent runs. If both expiry actions are off, show “Visual signal only.” Start timer creates a new run on every activation.

Drag a handle to reorder My timers. Drop on the upper half of another row to insert before it or the lower half to insert after it. The row menu offers Edit, Move up, Move down, and Delete timer. Each move command shifts the timer one position and is disabled at its respective boundary. The order persists between launches.

Running shows timers awaiting acknowledgment first, oldest expiry first. Ticking timers follow in deadline order, then paused timers. When a run starts, focus stays on Start so another run can be started. A notification opens the corresponding card.

| Phase | Time and label | Button | Menu and transition |
| --- | --- | --- | --- |
| Saved configuration | Each run gets a separate card | Start timer in the row | Create a run with a snapshot of current settings |
| Running | Remaining time, “Counting down,” “Out of {duration},” and “Ends at {time}” | Pause | Stop countdown removes the card immediately. A saved configuration stays in the list if present. Pause freezes the remaining time |
| Paused | Frozen remainder, “Paused,” “Remaining out of {duration},” and “Resumes with the remaining time” | Resume | Stop countdown is available. Resume uses the remaining time |
| Expired, sound playing | “Time is up,” elapsed value such as `+00:05` with “Time since completion,” and “Signal repeats until silenced” or “Signal is playing” | Green Done with a check mark | Acknowledgment stops the signal, plays the enabled completion sound once, and shows Completed before removing the card |
| Expired, silent or sound finished | Same outline, digits, and progress as the sound-playing state. The hint reads “Waiting for confirmation” | Green Done with a check mark | Acknowledgment plays the enabled completion sound once and shows Completed before removing the card |
| Stopped or acknowledged | No card | Start timer if the timer is saved | A deleted configuration stays deleted |

Each run gets its own ID and settings snapshot. Multiple runs of the same timer may be ticking, paused, or awaiting acknowledgment at the same time. Stop and acknowledge operate on the selected instance. Expiry occurs once at zero. Each expired card shows its own elapsed time in the indicator format, starting at `+00:00` and adding an hours field after `+59:59`.

A new expiry stops the previous timer signal. Play the new timer's sound if it is enabled for that run. If a tick finds several expiries, use the most recent expiry's sound settings. Every expired timer stays in the list until acknowledged.

The timer form contains Name, Duration, End signal, Launch application, and Completion sound, followed by Cancel and Create timer or Save. Accept durations from 1 second to 99:59:59. Edits affect future runs. When deleting a configuration with active runs, warn that existing countdowns will continue. Update section counts after each result.

### Timer settings layout

The create and edit forms place Name and Duration beside the three action groups on wide layouts. On narrow layouts the groups follow Duration, in the same order. [Interactive catalog example](preview.html#timer-form)

| Group | When it applies | Controls when enabled |
| --- | --- | --- |
| End signal | When the timer expires | Sound menu with a preview button, followed by the Repeat until dismissed checkbox. Blip is the default. |
| Launch application | Once at expiry | Application selector and launch command. Choosing Custom command… makes the command editable. |
| Completion sound | When you press Done | Sound menu with a preview button. Standard plays once by default. |

Use the [shared action groups](#shared-completion-options) and put the explanation under About timer actions.

### Running timers in the tray

Click the app icon to open the indicator menu. When runs exist, a Running timers section appears above the commands and shows the run count. List the ringing timer first, then expiries awaiting acknowledgment, ticking timers by nearest deadline, and paused timers. Each row shows the name, status, and time in the card's format. Use the timer runs in the model, including paused states and expired runs awaiting acknowledgment. The existing `GetActiveTimers` returns future deadlines only.

Selecting a row closes the menu and opens that run's card. The button on the card handles the signal. The Open command shows the main window on the first selection, including when it is minimized or behind another window. Repeating Open keeps the window visible. Open also works with an empty list or without the extension. When the last focused row disappears, move focus to an available menu command. Another click on the icon, Escape, or a click outside closes the menu. A keyboard dismissal returns focus to the icon. Account for screen edges and available height when positioning the menu. [Tray mockup](preview.html#tray)

## Stopwatches

A card shows name, status, time in 00:00:00 format, short context, and the primary action. Multiple stopwatches can run concurrently. New cards are added at the start. The Add card always comes last.

| Phase | Status and time | Action |
| --- | --- | --- |
| New or reset | “Ready to start,” `00:00:00` | Start begins measuring from zero |
| Running | “Measuring,” increasing time, and “Time since starting” | Pause preserves the elapsed time |
| Paused | “Paused,” fixed time, and “Measured time is saved” | Resume adds new time to the stored total |

The menu contains Reset, Rename, and Delete stopwatch. Reset stops the stopwatch, zeroes the time, and keeps the card. Disable Reset when the time is already zero. Rename shows the old name and preserves the measurement in every phase. Confirmed deletion stops the stopwatch and removes the card. New stopwatch has a name field, Cancel, and Create stopwatch. Rename stopwatch has Cancel and Save. A new card appears at zero with focus on Start.

## Alarms

A row shows, in order, time, name, rule, next date or “Disabled,” a switch with On or Off, and a menu with Edit and Delete alarm. Row order stays stable when time or enablement changes. For enabled schedules, recalculate the next occurrence after saving. A new alarm starts enabled. Disabling a future schedule leaves an existing event available for separate acknowledgment.

### Alarm settings layout

The create and edit forms place Name, Alarm time with seconds, and Repeat beside the two action groups on wide layouts. On narrow layouts, put the action groups below the schedule. Cancel and Create alarm or Save follow the fields. [Create example](preview.html#alarm-new) · [Edit example](preview.html#alarm-form)

| Group | When it applies | Controls when enabled |
| --- | --- | --- |
| Alarm signal | When the alarm fires | Sound menu with a preview button, followed by the Repeat until dismissed checkbox. Soft chime is the default. |
| Launch application | Once per alarm event | Application selector and launch command. Choosing Custom command… makes the command editable. |

Use the [shared action groups](#shared-completion-options) and put the explanation under About alarm actions. The visual event remains available with both groups off. The schedule switch stays in the alarm list and controls the calendar schedule.

Once shows the next occurrence of the chosen local time. If that time is now or has already passed, show its following occurrence. On selected days requires at least one day. An empty selection hides the date and shows “Select at least one day.” Weekdays selects Mon–Fri, Weekends selects Sat–Sun, and Every day selects Mon–Sun. Presets can be adjusted day by day. Show “Next alarm: {localized day}, {time}” under the rule, or “Enter a valid time.” In the edit form for a disabled alarm, this caption describes what will happen if enabled. The list continues to say Disabled.

### Current alarm event

When the alarm fires, expand a panel under its row with `signalBg`, the name and local event time, “Alarm went off,” and one Silence signal or Done button. The panel belongs to the same row group but remains distinct from schedule actions. The switch and menu still operate on the schedule. A one-time schedule turns Off automatically when it fires. Acknowledging a recurring event closes that event and preserves its future schedule. After a one-shot sound finishes, replace the button with Done. Deleting a row with an open event requires confirmation that the current alert will stop. Remove the schedule and event together afterward. In the background use [event feedback](#shared-event-feedback). Snoozing a ringing alarm closes the event and creates a separate nine-minute deadline. The switch controls the calendar schedule. A snooze remains active while the schedule is disabled. If both deadlines fall due, deliver them in order and deliver the calendar event last on a tie. The row shows the latest event. Deletion cancels both deadlines.

### Time boundaries and events

Track relative timer and stopwatch time independently of system clock adjustments. Active elapsed time includes suspend. Retain remaining or elapsed time unchanged while paused. On resume from suspend, an overdue timer expires once and shows the time since its deadline. Calculate the next alarm in local calendar time. Recalculate its future deadline after manual clock or time zone changes. If a spring clock change skips the requested hour, use the first valid time after the gap on the same day. In the repeated autumn hour, a calendar day and scheduled time produce at most one event per alarm. On wake, deliver the most recent elapsed event per schedule. Earlier missed events do not queue. A new event for the same alarm replaces any unacknowledged prior event and stops its sound. Attempt to launch the selected application once for each event. Acknowledgment and repeated sound do not repeat that attempt.

## Shared event feedback

For a timer or alarm in the background, send one notification per event, including silent events. Name the event and entity in the title, for example “Time is up · Focus.” Where the server supports `actions`, Open leads to the timer card or alarm panel. The primary button on that screen handles sound and acknowledgment. With no notification actions, users can open the app through the panel or launcher. Without a notification server, use the available tray indicator to signal a pending event. Regardless of environment, show the event the next time the main window opens. Opening a notification for an already acknowledged event goes to its section. New events leave focus with other apps or the current form. [Freedesktop.org notification specification](https://specifications.freedesktop.org/notification/latest/protocol.html)

## Shared completion options

| Sound | Application | Result |
| --- | --- | --- |
| On | Off | Event and sound |
| Off | On | Event and one application launch |
| On | On | Event, sound, and one application launch |
| Off | Off | Event and Done |

- Give each action group its own switch. Turning it off collapses its fields, removes them from the tab order, and preserves draft values and the saved sound or launch method. The visual alert remains available with every action turned off. Keep long headings and help text readable by wrapping them. Scroll the active field into view during keyboard navigation.
- Put the sound menu and a 36 × 36 play/stop button with a tooltip and an accessible name in one row. Choose audio file… opens a native picker. Canceling preserves the previous choice. Confirming shows the file name and makes it available for preview. Play the preview once, independently of the event audio, and stop it when its sound changes, its group is turned off, or the form closes. Show an error in the group if the file is unreadable or playback fails. If the file fails during an event, keep the visual event, a clear reason, and Done.
- Use a lightly tinted neutral surface, a thin `line` border, the standard group radius, and 12 px padding. Use the existing switch and button colors, 36 px minimum targets, and a visible focus outline.
- After stopping the primary timer alert, Done plays the selected completion sound once when enabled. If the file is unavailable, Done still closes the card.
- Launch application reveals a system picker and Launch command. Choosing an app shows the command in a read-only field. Custom command… makes the field editable. Save one launch method. An empty or invalid command gives an error when enabled. Execution failure appears at the event and acknowledgment remains available. Silencing the alert leaves the external app running.
- On a write error, keep the form and entered fields. Trim surrounding whitespace and require a nonempty name before confirming. Use “Untitled” in the list for a legacy blank name until it is edited. Save long names in full and wrap or shorten them only on display.
- Validation errors name the constraint. Examples include “Enter a name,” “Duration must be greater than zero,” “Enter minutes from 0 to 59,” “Choose a sound or file,” and “Choose an application or enter a command.” Summarize errors above the action buttons in field order.

If event storage fails, show a localized reason and keep acknowledgment available. Deliver the visual and sound effects at the deadline and retry storage in the background. A pending application launch waits for confirmed storage. Closing or replacing the event cancels a launch that has yet to start.

## Settings

Settings uses the subtitle “General application preferences.” Separate setting rows with `line`.

**Theme** offers System, Light, Dark, and High contrast. System is the default and follows desktop high contrast and light or dark appearance. An explicit choice selects an app palette independently of the desktop theme. Apply a theme after successfully saving it and keep it across launches.

1. **Start at login** makes timers and alarms available after login.
2. **Show countdown in the indicator** shows the time left before the next timer or alarm beside the panel icon. Use the smallest positive remaining time among running timers, future calendar alarms, and active snoozes. When they tie, prefer the timer. Show `MM:SS` when the chosen timer's original duration is below one hour and `HH:MM:SS` for longer timers and alarms. Exclude paused timers, completed events, stopwatches, and disabled calendar schedules. With no deadline, show the icon. If the panel cannot display text by the icon, explain this beside the option and keep the countdown available in the main window.
3. **Interface language** offers System language, English, and Russian. Explain below it that applying the change requires restarting the app.

Save each setting as it changes. Checkboxes take effect immediately. Apply the language on the next process start. On a save error, restore the saved setting and show a local error. Done, the system close action, and Escape all dismiss Settings.
