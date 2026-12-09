# UI/UX design for the Time app

> For the current interface, follow the [Time design system](../design-system/README.md). This specification records the original design requirements for reference.

**Timers, stopwatches, and alarms**

Version 1.0 · December 7, 2026

## 1. Design goals and scope

Update the existing app's interface. Preserve the features shown in the six reference screenshots, give stopwatches their own section, separate saved timers from active countdowns, remove duplicate controls, and make the screen structure easy to follow.

The mockup defines the layout, states, and transitions. The system indicator, autostart, sound files, and application launching require separate work in the Linux implementation. The interactive prototype demonstrates behavior locally without running application commands. Sample times, names, states, and settings are for demonstration.

The original screen mockups followed the interactive prototype's sections, placement of major elements, and action labels. Vector drawings made the layouts legible on the page.

Source material includes the user brief and six supplied images: `image(3).webp`, `image(4).webp`, `image(5).webp`, `image(6).webp`, `image(7).webp`, and `image(8).webp`. External standards and compatibility with specific Linux environments are outside the scope of this design.

## 2. Key design decisions

1. **Three separate sections:** Timers, Stopwatches, and Alarms. Creation and editing use dedicated forms without a control for changing the item type.
2. **Two lists in Timers:** My timers contains saved configurations. Running displays current countdowns as cards.
3. **One place to perform each action:** start from the saved row. Pause, resume, and silence the signal from the card. Edit and delete from the saved row's menu.
4. **Navigation and primary actions at the top:** the shared header provides section navigation and settings. The row below contains the section heading and the create button.
5. **Borderless time fields:** use large digits, colons, and unit labels. Hide persistent borders and omit embedded stepper buttons.
6. **Sound and application launching are independent.** Users can enable both, either, or neither.
7. **Consistent visual design:** a shared grid, consistent fields and menus, a common button hierarchy, and a custom window header.
8. **Scope is limited to the required features.** History, analytics, search, additional categories, stopwatch laps, and new system integrations are outside this design.

## 3. Screen map

| Section | Main screen | Create and edit | Additional states |
|---|---|---|---|
| Timers | My timers and Running | Timer form with name, duration, and actions on expiry | Empty list, countdown, pause, expiry, context menu, and saved timer deletion |
| Stopwatches | Stopwatch cards | Create or rename a stopwatch | Zero, measuring, paused, reset, and deleted |
| Alarms | List of alarms and schedules | Alarm form with name, alarm time, repeat rule, and actions when it goes off | Enabled, disabled, sounding, one-time alarm, and repeating schedule |
| Settings | General application preferences | Start at login and countdown label | Settings enabled or disabled |

### 3.1. Shared header and section header

The shared header contains the app name Time, the three sections, and Settings. Below it is the active section heading with a short caption and one context-specific create button on the right. Its label follows the section: Add timer, Add stopwatch, or Add alarm.

Both header rows are free of controls for editing, deleting, starting, pausing, stopping, or silencing a selected item. These actions belong to the relevant row or card.

Inside Timers, users can switch between My timers and Running. Each is a separate list. The count beside Running matches the visible countdown cards, including paused cards and expired cards awaiting acknowledgement.

### 3.2. Forms and dismissal

Each form provides one confirmation button. Use Create timer, Create stopwatch, or Create alarm when creating, and Save when editing. Use Cancel to leave without saving. Omit the duplicate close button at the top. Settings closes with a single Done button.

Empty states point to the existing create button in the header and omit a second create button in the center.

## 4. Timers: saved configurations and current countdowns

### 4.1. My timers

Each row contains a name, a duration, a short summary of the actions on expiry, a primary action, and a “⋯” menu.

For an inactive timer, the primary action is Start timer. While a countdown exists, it changes to Open countdown, which takes the user to the existing card without starting, stopping, or pausing the timer.

The row menu contains only actions for the saved configuration:

- Edit opens the timer form.
- Delete timer removes the saved configuration.

Use the row action for starting. Omit start checkboxes and a separate global start button. Clicking the row itself leaves the countdown state intact.

### 4.2. Running

A card represents each current countdown. It contains:

- the timer name
- an explicit text state
- the remaining time in large digits
- the duration or other brief information that helps show progress
- one primary button matching the current state
- a “⋯” menu for stopping a running or paused countdown

Remaining time stops at zero when the timer expires. Pausing holds the remaining time. The order of the cards stays stable between clock ticks. Where a card uses color or a progress bar, text and a number also communicate its meaning.

### 4.3. One countdown per saved timer

Each saved timer can have one current countdown. Different timers can run at the same time. This retains the simple model of the original list, where each timer had one running state, and avoids managing several instances of one configuration.

Starting a timer opens Running and reveals the new card. Open countdown in the saved list returns to the same card.

### 4.4. Countdown settings captured at start

Each countdown uses the name, duration, and actions on expiry captured at the time it started. Editing the saved timer affects its next run.

When editing a saved timer with an active countdown, show **“Changes take effect on the next run.”** The current countdown and its alert keep their original settings.

### 4.5. Deleting a saved configuration and stopping a countdown

These actions have distinct scopes:

| Action | Location | Result |
|---|---|---|
| Stop countdown | Active card menu | Ends the current countdown and removes its card. The saved configuration remains if the user has not deleted it separately. |
| Delete timer | Saved row menu | Removes the saved configuration. A countdown that has already started continues with its own settings. |

When deleting a saved timer with a current countdown, show **“Current countdowns will continue.”** Users can still manage the card under Running. Acknowledging its expiry leaves the saved configuration deleted.

Keep editing, deletion of the saved configuration, and starting another run in the saved list. The card controls the current countdown.

### 4.6. Timer state matrix

| State | Saved row action | Primary card action | Card menu | Result of the primary action |
|---|---|---|---|---|
| Ready to start | Start timer | No card | None | Create a countdown and open Running |
| Counting down | Open countdown | Pause | Stop countdown | Hold the remaining time |
| Paused | Open countdown | Resume | Stop countdown | Continue from the saved remaining time |
| Time is up, sound is playing | Open countdown | Done | None | Silence the current alert, acknowledge expiry, and remove the card |
| Time is up, sound is off or the one-shot sound has finished | Open countdown | Done | None | Acknowledge visual expiry and remove the card |
| Expiry acknowledged | Start timer, if the configuration is still saved | No card | None | A new countdown can start |

Pause preserves the option to resume. Stop countdown ends the current run. Open countdown leaves its state unchanged.

## 5. Timer form

Form contents:

1. The heading New timer or Edit timer.
2. Name.
3. The Duration group with hours, minutes, and seconds fields.
4. The When the timer ends group with independent options for playing a sound and opening an application.
5. Cancel and one confirmation button.

The duration must be positive. Minutes and seconds accept values from 0 to 59. Display errors below the form fields and above the action buttons. Preserve the other values the user entered.

The time fields visually form a single value, `00 : 25 : 00`. Each field stays editable and keyboard accessible. Label the parts hours, minutes, and seconds. Keep the focus state visible without persistent borders.

Keep weekday selection and alarm settings in the alarm form.

## 6. Stopwatches

A stopwatch measures elapsed time. It has its own section, lifecycle, and simple creation form.

The card displays the name, elapsed time, and one primary action:

| State | Time | Primary button |
|---|---|---|
| New or reset | Zero | Start |
| Measuring | Increasing | Pause |
| Paused | Held | Resume |

The card menu contains Reset, Rename, and Delete stopwatch. Reset stops measurement and returns the value to zero. Renaming preserves the elapsed time. Deleting removes the stopwatch.

The creation form needs only a name. Duration, alarm time, weekdays, and actions on expiry belong to other item types. Laps and result history are outside the current scope.

## 7. Alarms

### 7.1. Alarm list

Each row shows the alarm time, name, repeat rule, and one switch for enabling the schedule. The “⋯” menu contains Edit and Delete alarm.

The switch controls future events. A separate action silences an alert that is already sounding.

### 7.2. Alarm form

Form contents:

1. Name.
2. Alarm time with hours, minutes, and seconds.
3. The Once or On days of the week repeat rule.
4. For repeating alarms, individual days and the Weekdays, Weekends, and Every day shortcuts.
5. Independent options for playing a sound and opening an application.
6. Cancel and either Create alarm or Save.

**Alarm time retains seconds.** The original form has three time fields. Hours accept 0 to 23, minutes and seconds accept 0 to 59. Repeating alarms require at least one selected day.

Once picks the next occurrence of the specified time. Display the result below the repeat settings, such as “Next: today, 18:00” or “Next: tomorrow, 07:30.” Keep calendar date selection outside the form, as in the reference screens.

Weekdays selects Monday through Friday, Weekends selects Saturday and Sunday, and Every day selects all days. Users can adjust any individual day after applying a shortcut.

### 7.3. Alarm events and silencing

When an alarm goes off, show an explicit active alert state and a separate Silence signal action. If sound is off, use Done to acknowledge the visual event.

Acknowledging the current event preserves the schedule of a repeating alarm. After a one-time alarm goes off, its schedule turns off automatically and the alarm stays in the list.

If application launching is enabled, open the application once per event. Silencing the alert leaves the application open.

## 8. Actions when a timer ends or an alarm goes off

The timer and alarm forms use the same layout for these options. Each item type keeps its dedicated form.

### 8.1. Sound

**Play a sound** reveals:

- the selected sound or file
- an option to choose a custom file
- a Preview button to play the selected sound
- a Repeat until dismissed option

Preview plays the selected sound for testing while leaving timers and alarms unchanged. Repeat controls playback for the current alert only.

### 8.2. Application

**Launch an application** reveals an application chooser and an option to enter a custom command. Show the resulting configuration before the user saves.

In the prototype, these fields demonstrate how users configure the action. The prototype runs locally and leaves commands and programs on the user's computer untouched.

### 8.3. Supported combinations

| Sound | Application | Behavior |
|---|---|---|
| On | Off | Visual event and sound |
| Off | On | Visual event and one application launch |
| On | On | Visual event, sound, and one application launch |
| Off | Off | Visual event only, with Done to acknowledge |

Turning off either option leaves the other as set by the user. Settings saved for an inactive option do not affect the current action.

## 9. General settings

Retain the two original settings:

- **Start at login** controls whether the application starts automatically at login.
- **Show countdown in the indicator** controls the label showing the remaining time.

The second setting contains a **design assumption about where the label appears**. The original form shows “Show countdown label.” The supplied screenshots do not show the location of the label. Preserve the feature and confirm its exact placement in the system during implementation.

The interactive mockup changes only its local copies of the settings. The Linux configuration stays unchanged.

## 10. Shared interaction rules

### 10.1. Action hierarchy

Use the shared header for navigation and settings and the section header for creation. Give each row or card its own primary action. Put secondary actions for that item in its “⋯” menu. The placement and label of each action should match its scope.

List entries can each have a button for their own operation. Use one start control per timer and keep that control in the row.

### 10.2. States and feedback

- Starting a timer reveals the new countdown card.
- Pausing holds the remaining time and changes the button to Resume.
- At expiry, the time stays at zero and the card says Time is up.
- Acknowledging the alert removes the current card in one step.
- Deleting a saved configuration leaves its current countdown running.
- An invalid time displays an explanation above the form buttons and preserves the other entered values.
- Long names leave buttons and numerical values visible.

### 10.3. Keyboard access and readability

Make every action keyboard accessible. Label fields and give icon buttons accessible names. Keep focus visible. Use tabular digits so numbers stay aligned as time changes.

On narrow screens, let elements wrap and put cards in one column. Keep required actions visible without hovering. Express the paused, counting down, and expired states with text as well as color.

These requirements guide implementation and testing. Certification and verification against external standards are outside the scope of this design.

## 11. Feature coverage

| Feature | Design | Status |
|---|---|---|
| Add a timer | Add timer as the primary button and a dedicated form | Retained |
| Edit a timer | Edit in the saved row menu | Retained and moved |
| Delete a timer | Delete timer in the saved row menu | Retained with clearer scope |
| Start a timer | One Start timer button in the row | Retained with duplicate controls removed |
| Stop a timer | Stop countdown in the card menu | Retained |
| Silence an alert | Primary button on an expired card | Retained |
| Separate lists for saved timers and countdowns | My timers and Running | Added per the brief |
| Active timer shown as a card | Running screen | Added per the brief |
| Pause and resume | Primary card button changes with the state | Refined in the new design |
| Stopwatches | Dedicated section and form | Added per the brief |
| Alarms | Dedicated section and form | Retained as a separate item type |
| Hours, minutes, and seconds | In both time forms | Retained with an updated presentation |
| One-time alarm | Next occurrence of the selected time | Retained |
| Arbitrary weekdays | Individually selectable days on the alarm form | Retained |
| Every day, weekdays, and weekends | Shortcuts for selecting days | Retained |
| Enable an alarm schedule | Switch in the alarm row | Retained |
| Select a sound or file | Expanded sound group | Retained |
| Preview a sound | Preview next to the selected sound | Retained |
| Repeat a sound | Repeat until dismissed | Retained |
| Open an application | Independent option | Retained without requiring the user to choose only one action |
| Custom command | An option when configuring application launching | Retained |
| Sound and application together | Two independent options | Changed per the brief |
| Start at login | General settings | Retained |
| Countdown label | General settings | Retained with placement assumed |
| Custom window design | Shared header and common components | Added per the brief |

## 12. Mockup acceptance scenarios

1. Open My timers, start a timer, and find its card under Running. In the saved list, Open countdown replaces the start action.
2. Start a second timer and confirm that two independent cards are visible at the same time.
3. Pause the countdown from its card and resume it. Check that the saved row leaves countdown controls on the card.
4. Stop a countdown from its menu. Confirm that its saved timer is still available for another run.
5. Edit a saved timer during a countdown. The current countdown continues with its original settings.
6. Delete a saved timer during a countdown. The warning says the current countdown will continue, and the card stays accessible.
7. Wait for or simulate expiry. Done removes the card and silences the alert if it is still playing.
8. Create a stopwatch, start it, pause it, resume it, and reset it from the menu. Check that its form needs only a name.
9. Create an alarm with individually selected weekdays. Change the days after selecting Weekdays or Every day.
10. Confirm the alarm form offers hours, minutes, and seconds and displays the next occurrence for a one-time alarm.
11. Enable sound and application launching together. Check that each remains enabled. Disable both and confirm a visual event still appears.
12. Acknowledge an event for a repeating alarm and confirm that its schedule remains enabled. A one-time alarm turns off after going off and stays in the list.
13. Open Settings and find the two original options. Confirm the header contains only navigation, settings, and the create action across its two rows.
14. Check the forms and narrow layouts. Confirm the time fields have no persistent borders, names leave buttons visible, and Cancel in the form actions is the only visible button for dismissing the form without saving.

## 13. Design assumptions

- One current countdown per saved timer. Different timers can run simultaneously.
- Changes to settings apply at the next start.
- Deleting a saved timer leaves its current countdown running.
- A one-time alarm goes off at the next occurrence of the selected time.
- An expired timer card stays visible until acknowledged, then disappears. There is no separate history.
- Silencing an alarm leaves a repeating schedule enabled and any launched application open.
- The countdown label is understood as a label in the system indicator. The reference screenshots do not show its location.
- The prototype demonstrates local states and transitions. The background process, notifications, sound, files, autostart, and command launching are implementation tasks.

These assumptions resolve ambiguities in the design. Each can change independently of the three-section structure and the principle of one place to perform each action.
