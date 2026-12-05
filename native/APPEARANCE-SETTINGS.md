# Appearance and System Clock

Appearance uses the existing shared Clay Settings workspace, choices, switches, information dialogs and confirmation dialogs. The interface retains its approved palette, Monogram typeface, icons, gutters and sticky header.

## Appearance

- **Theme / Typeface / Icons:** describe the current compiled MinPocket Default, Monogram and Pixelarticons assets. Theme installation and shared text scaling remain separate work.
- **Animations:** enables interface transitions. Disabled animations snap to their final state and stop cosmetic animation deadlines. The critical battery indicator remains statically red and visible.
- **Motion:** Normal or Reduced. This choice appears while animations are enabled. Reduced removes Home and Settings sliding/resizing and tray entrance/exit motion. Non-spatial feedback remains available to SDK consumers.
- **Button hints:** controls optional standard workspace, picker and keyboard footers. Explicit keyboard help and essential modal action labels remain available. Buttons and their shortcuts continue to function.
- **Status bar:** contains Battery percentage, Wi-Fi indicator and Task indicators switches. Critical alerts remain informational and always visible. Hiding normal percentage readings retains the battery icon. Critical non-charging readings force the red percentage back into view. Wi-Fi icon visibility never changes Wi-Fi, SSH or its sleep policy. Hidden task indicators never stop tasks or suppress notifications.
- **Artwork transitions:** Standard or Instant for card focus/resize and card-caption transitions. The background artwork retains its existing immediate selection behavior. This choice stays informational while animations are off.
- **Restore appearance:** confirms before restoring Appearance defaults. It preserves Clock, Display, Sound, Network, controls and battery protection.

Defaults match the previous launcher: animations enabled, Normal motion, button hints enabled, optional status indicators enabled, Standard artwork transitions.

## System → Clock

Clock settings live under System, separately from Appearance. Clock display supports Hidden, 12-hour and 24-hour modes. Both visible formats use two-digit hours and minutes; 12-hour format adds AM/PM. The bounded raster reserves enough width for both formats and keeps the tray's visible right edge aligned. Clock updates retain minute-only glyph caching. Hidden display does not change the operating system clock.

The Clock page also reports the existing local timezone. Restore clock confirms before selecting the default 24-hour display. It does not change time, timezone or Appearance preferences. Time setting and timezone selection are outside this update.

## Persistence and SDK

The asynchronous Settings store saves eight validated preferences after Data readiness. Its compile-time mask-width guard covers the extended key count. Missing preferences use the previous interface defaults. Atomic publication writes `/run/minpocket-appearance` with version, animations, reduced motion and button hints. The root-owned runtime file has mode `0644`.

UI runtime 1.13.0-r1 provides the additive `minpocket-appearance.h` API. Shared components and custom renderers can follow the same policy. OS hosts configure their thread-local policy explicitly after the boot frames; independent SDK consumers refresh the published file at most every 250ms. Invalid files retain the last valid policy. Previous versioned symbols and public structures remain compatible. Installed applications retain their pinned runtime; applications using older runtimes need an update to adopt the new policy. The global OS tray follows the settings over all applications.

See the SDK README and `examples/appearance.c`. Tests cover durable defaults, conditional rows, reset isolation, interrupted animation, all 1440 clock values, bounded clock metrics, critical percentage visibility, live SDK propagation and native device captures. Device evidence and packages remain private under `localdev/appearance-settings-20261125/`.
