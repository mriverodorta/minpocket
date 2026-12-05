# Input+

MinPocket's standalone controller diagnostic borrows the controller test workflow from Launchpad Input+. It uses the shared SDK Clay document host, native pixel/font renderer, theme policy, system controller legends, and the .app SDK session
channel. The current app covers the MP1's built-in controls and single stick.
System-reserved controls such as Power and Function remain with the session.

In Controller, press Y to calibrate. The screen in the diagram shows the
saved calibration and stick trail. Release the stick while Input+ samples its center,
sweep the full range, and press A to preview the correction. Use Left and Right
to tune the deadzone. Start saves the profile. X selects the defaults, and Start
restores normal uncalibrated forwarding. B discards any unfinished changes.
The input broker reads the profile on foreground changes and applies the same
mapping to initial and live axis events. Input+ receives the original values.
The app and joystick sampling remain off the first-frame path.

The Makefile's preview target runs simulated controls through the state machine
and writes 960 × 720 PNGs. The package target uses TARGET_CC and SDK to
build a separately installable ARM64 package. The app requires a launcher
build with the matching input broker changes to apply calibration system-wide.
The PNGs depict simulated input and do not require an attached MP1.
