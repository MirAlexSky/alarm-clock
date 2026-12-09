# Foundations

[Contents](README.md) · [Exact values](tokens.json) · [Examples](preview.html)

## Color and themes

| Token roles | Uses |
| --- | --- |
| `canvas`, `surface`, `subtle` | Canvas and time display · header, rows, cards, and forms (white in the light theme) · neutral fill for the selected section, Pause button, counters, and unselected days |
| `text`, `muted` | Heading, value, or field label · help text, metadata, or secondary state |
| `accent`, `onAccent` | Create, confirm, resume, selected days, and switches that are on · contrasting text or check mark over the accent. Accent text also marks navigation and supporting actions on `surface` or `canvas` |
| `accentHover`, `accentPressed`, `hover`, `pressed` | Hover and pressed states for accent and neutral buttons, respectively |
| `danger`, `dangerHover`, `dangerPressed`, `onDanger` | Errors, destructive actions, destructive button states, and the text inside those buttons |
| `signalBg`, `signal` | Warm event surface, text, marker, and completion indicator |
| `line`, `control`, `focus` | Decorative divider · identifiable control border · external keyboard focus outline |
| `disabledBg`, `disabledText` | Background and text of a disabled control. Give a reason nearby when it is unclear why the action is unavailable |
| `overlay`, `shadow` | Backdrop for an application modal · pop-up menu shadow. Motion effects and background blur are optional |

The light theme uses the reference palette in the tokens. The dark theme preserves relative lightness and color roles. The high-contrast theme gives cards and controls pronounced boundaries and strengthens the focus outline. When the application follows the system theme, desktop high contrast takes precedence over the light or dark preference. See the [handoff](handoff.md#linux-and-gtk-3) for support for specific desktop themes.

All text, including small captions, requires at least 4.5:1 contrast on its surface. Meaningful borders, markers, switch positions, and visible focus require at least 3:1 against their surroundings. Use `line` for decorative boundaries such as row dividers. Name and command fields use a `control` border. Time groups use an explicit label, units, and a shared neutral background. Draw a 2 logical px focus outline with a 2 logical px gap matching the surrounding surface so a blue outline stays visible against a blue button. Increase the outline to 3 logical px in high contrast. Reinforce state colors with text, a symbol change, or a position change. The visual requirements use WCAG 2.2 criteria. [WCAG 2.2](https://www.w3.org/TR/WCAG22/)

## Typography and time

Body text inherits the system UI font. Use Noto Sans for visual comparisons and DejaVu Sans as the body fallback. See `type` in `tokens.json` for size, line height, and weight. The dimensions below are at 100% and scale with the user's font. Use default letter spacing and sentence case.

| Style | Role | Size / line height / weight |
| --- | --- | --- |
| `caption` | Help text, time units, and metadata | 12 / 18 / 400 |
| `body`, `label` | Values, buttons, field labels, and card names | 14 / 20 / 400 or 600 |
| `brand` | Time in the header | 18 / 24 / 700 |
| `title`, `dialogTitle` | Section heading and form heading | 22 / 30 / 700, 26 / 34 / 700 |
| `rowTime`, `timeField`, `displayTime` | Row time, editable time, and card time | 22 / 30 / 400, 40 / 48 / 400, 44 / 54 / 400 |

- Use tabular figures for numeric displays and fields. Fall back to DejaVu Sans Mono or the system monospace font in the numeric area. Allocate space for separators and reserve width for the full value range so that buttons and metadata stay in place as time changes.
- The timer card and saved row show `MM:SS` for a duration below one hour and `HH:MM:SS` for longer durations. Preserve the format throughout a run. The timer hours field supports 0–99 hours, as in the existing form. Stopwatches always show `HH:MM:SS` and expand the hours slot as needed. Increase the slot for each new digit, keep the number on one line, and display every hour digit.
- The Russian locale uses 24-hour time. Alarm rows and next-occurrence captions show `HH:MM` or `HH:MM:SS` when seconds are nonzero. Forms always show all three parts. Provide a localized phrase with units for assistive technology.
- English is the source and fallback language. The interface follows the system language by default, with English and Russian available in Settings. Translate short action and entity labels as full phrases. Supply plural forms for counters. The short On and Off labels in alarm rows have full accessible equivalents. For RTL, reverse the order of row regions and the action bar, and isolate numeric displays and commands by direction. Start the week on the day specified by the system calendar in both the form and the alarm list. The Russian system locale starts on Monday.

## Spacing and window layout

The base increment is 4 logical px. Use the logical measurements in `space`, `size`, and `layout` for all pixel densities. At larger font sizes, treat heights as minimums and allow text and controls to grow and wrap. Actions stay accessible when translation or scaling reduces available width below the design assumptions.

| Available content width | Layout |
| --- | --- |
| ≥ 960 | Canvas margins of 24 and header height of at least 64. Running timers and stopwatches use three columns |
| 640–959 | Canvas margins of 24. Timers and stopwatches use two columns. Move row actions to a second line if they would collide with the name or time |
| 480–639 | Canvas margins of 16. Navigation occupies the second header row. Cards use one column and row actions wrap |

At 640 or wider, all three tabs share the upper row when their full labels, the app name, Settings, About, and the system window buttons fit. Otherwise move the tabs together to the second row and let their labels wrap. Settings and About stay in the upper row. The content uses its own width to choose the card and row layout.

Center the content with a maximum width of 1200. Test a minimum window of 480 × 360 and start at 1024 × 600. When a group is narrower than its assigned minimum, use the number of columns that fits even within a width range above. Read cards in row-major order from left to right in LTR. Use a 16 gap, 20 card padding, and 16 padding for compact cards. Corner radii are 8 for controls, 12 for groups and cards, and up to 14 for the window frame. The hit target is at least 36 × 36, including icons and the invisible area around switches.

Wide forms have a maximum width of 900. With at least 720 available, timer and alarm forms use two equal columns with a vertical divider. Use 24 for inner padding and 48 between column contents with the divider centered. Below 720 use one column and a horizontal divider. Keep the time fields on one line when they fit. At extreme scale, labels may wrap and time fields may stack vertically in logical order with labels. Stopwatch forms and settings use one column up to 600. At low heights scroll the form body and keep the header and bottom actions accessible. When both pinned regions cannot fit, scroll the entire form. When a control receives focus, scroll it fully into view with its outline.

## Icons and motion

The launcher, main window, About dialog, and normal tray indicator use the
full-color `io.github.alarm-clock-applet` icon. PNGs from 16 × 16 through
512 × 512 are installed in the `hicolor` theme. On timer expiry or when an
alarm fires, the indicator plays 12 ringing clock frames at 50 ms each.
The cycle repeats while any event awaits acknowledgment. An expired timer
shows the time since expiry beside the icon, such as `+00:05` or
`+01:00:05` after an hour. With the GNOME Shell 42 extension, the digits
smoothly fade from 100% to 50% opacity in 600 ms and return to full opacity
in 600 ms. The 1.2-second cycle continues across second updates. The label
stays in place. When system animations are disabled, show the first frame
and an opaque label. Restore the normal icon when the last event is
acknowledged or snoozed. Timer and alarm notifications use the same
full-color application icon.

| Meaning | Image and icon theme name |
| --- | --- |
| Create | 16 × 16, `list-add-symbolic`, paired with the entity name |
| Context menu | Three horizontal dots, `view-more-symbolic`. Accessible label “Actions for {name}” |
| Sound file or application | Native selector with the system disclosure indicator. Disclosure state and selection are keyboard-accessible |
| Error or event | Optional 16 × 16 icon. A label and programmatic semantics are required |

When a theme lacks a symbol, use the visible `+` and `⋯` for creation and menus. The 6 × 6 blue dot beside the app name is decorative. A 6 × 6 status dot sits beside its label and does not take keyboard focus. Rounded outlines and symbols use semantic text or accent colors.

Allow up to 100 ms for hover and up to 160 ms to open a menu or details. Card digits update immediately and leave card positions stable between ticks. Use 0 ms when system animations are disabled. Feedback and focus appear immediately. [GNOME accessibility guidelines](https://developer.gnome.org/hig/guidelines/accessibility.html) · [Scaling and adaptive layouts](https://developer.gnome.org/hig/guidelines/adaptive.html)

Variant 1 retains the original pulsing inset outline. It is 5 px wide, reaches 84% opacity, and uses a 600 ms cycle. Adjust these values in the experimental catalog. With reduced motion, start the preview manually. [Pulse controls in the catalog](preview.html#signal-pulse)

### Ringing card motion

In Variant 1, the inset outline pulses using the current design values. The additional effect plays when requested or when the variant changes during playback. Adjust pulse duration and the delay between pulses for each effect. Single Pulse stops playback after the first effect. Done on the card stops the preview.

| Variant | Motion | Variant parameters |
| --- | --- | --- |
| Microshake | Short, damped side-to-side movement | Travel, oscillation count |
| Sway | The card gently rocks around a point near the top edge | Angle, damping |
| Spring bounce | The card rises and settles softly | Height, secondary rebound |
| Squash and recoil | The card briefly compresses and springs back | Compression, recoil strength |
| Sound echo | Rounded outlines radiate outward | Reach, wave count |
| Edge highlight | A narrow highlight sweeps across the upper border | Length, brightness |
| Corner pulse | Four markers approach the corners and fade | Travel, marker length |
| Vibration lines | Two pairs of short arcs move outward at the sides | Travel, arc length |
| Halo | A soft glow appears and fades around the card | Radius, brightness, independent fade-in and fade-out curves |
| Sparks | Small particles spread from the corners in a short wave | Reach, particle count |

Physical variants return to the starting position. Text and buttons stay stationary during decorative variants. Short damped oscillations and particles use techniques from game feedback. [Juicing Your Cameras with Math](https://media.gdcvault.com/gdc2016/Presentations/Eiserloh_Squirrel_JuicingYourCameras.pdf#page=11) · [Juice It or Lose It](https://gdcvault.com/play/1016789/Juice-It-or-Lose)

Tune the halo fade-in and fade-out independently in each example. Options are sharp, smooth, linear, ease-in, and ease-out. The initial effect uses an ease-out fade-in and a smooth fade-out.

### Variant 2 · On-card acknowledgment

The card shows a steady outline. The card and button each offer the same ten effects with independent duration, pause, repeat, and effect parameters. Both sets offer No Animation. Replay restores the card and starts the selected effects. Settings persist when changing effects or replaying.

Done uses the blue accent or the green `success`, `successHover`, `successPressed`, and `onSuccess` roles for each theme. The thin check mark occupies `1em`. The bottom edge adds depth. When hovered, the face brightens and rises 1 px. When pressed, it moves down 2 px from rest or 3 px from hover.

Acknowledgment stops the selected effects. The text changes to Completed immediately and the thin check mark transitions to an accent check mark over 140 ms. The card stays opaque for the first 250 ms and fades out completely by 700 ms. With reduced motion, the check mark appears immediately and the card fades without spatial movement. Keyboard focus moves to Replay after the card disappears.

GTK uses the agreed combination of a steady outline and green button. The halo has a radius of 12 px and a peak opacity of 35%. It rises over 480 ms with an ease-in curve, fades linearly until 1500 ms, and pauses for 300 ms. At its peak the button starts shaking with five damped oscillations up to 4 px over 300 ms. The button pauses for 1500 ms. Both phases use the same frame clock and 1800 ms period. The halo holds its peak brightness at the first frame of button movement.

The active Done button shows a pointing-hand cursor. On acknowledgment, GTK stops the signal immediately and shows Completed with an accent check mark and the normal cursor. The card disappears in 700 ms. With system animations disabled, omit the halo, shake, and fade. The acknowledgment text remains visible before the card is removed.
