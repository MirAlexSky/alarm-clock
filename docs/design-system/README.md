# Time · Design System 1.0

The Time design system is the current reference for the Alarm Clock interface on Linux. It covers timers, stopwatches, and alarms. The implementation uses C and GTK 3. These materials can be opened locally without building the application.

| Resource | Purpose |
| --- | --- |
| [Foundations](foundations.md) | Themes, color, typography, spacing, icons, motion, and localization |
| [Components](components.md) | Anatomy, sizes, states, and interaction contracts |
| [Screens and transitions](patterns.md) | Layout and complete flows for timers, stopwatches, alarms, and settings |
| [Handoff and acceptance](handoff.md) | Mockup references, Linux implementation, accessibility, and acceptance scenarios |
| [GTK 3 implementation](implementation.md) | Storage, migration, and verification for the desktop app |
| [Tokens 1.0.0](tokens.json) | Numeric values and semantic colors for GTK 3 and the visual catalog |
| [Visual examples](preview.html) | Light, dark, and high-contrast screens and states. Open the file in a browser. [Tray panel](preview.html#tray) · [Ringing timer card](preview.html#timer-finished) |
| [Historical UX specification](../ux/timer-ux-spec.md) | Original project flows and rationale |

## How to use these materials

1. Use the current design system for appearance and behavior. The original UX specification provides historical context.
2. Use `tokens.json` for exact sizes and colors. The documents above define on-screen labels, layouts, transitions, and verification criteria. `preview.html` combines them in fixed examples. The screen contracts define transitions in the running application.
3. Assign tokens according to each element's role. When adding a state, update the component description, acceptance scenario, and visual example. When changing a value or color, edit `tokens.json` and regenerate the catalog variables and layout thresholds as described in the [handoff](handoff.md).

In the [timer](preview.html#timers) and [alarm](preview.html#alarms) examples, adjust the gradient height above the Add button. The sliders stay in sync and start at the application's value. The number on the right gives the height in pixels. Scroll up from the bottom of the list to see the effect.

In the Card Pulse example, adjust the cycle duration, peak opacity, pulse width, and cycle count. Select Replay to run the effect again with the current settings. [Pulse controls](preview.html#signal-pulse)

In Variant 1, compare 10 effects layered over the current pulse. Each effect has its own sliders and retains its settings for the session. The Pulse Only switch shows the original signal. In Variant 2, configure the card and button independently, pick a button color, and select Done to see the completion. [Variant 1](preview.html#signal-motion) · [Variant 2](preview.html#signal-completion) · [Effect parameters](foundations.md#ringing-card-motion)

Try the action switches, sound menus, and preview buttons in the settings examples. [Timer form](preview.html#timer-form) · [Alarm form](preview.html#alarm-form)

See the [mockup mapping](handoff.md#mockup-mapping) for screen-by-screen verification. The visual examples cover scaling, target sizes, dark and high-contrast themes, compact layouts, and keyboard behavior.
