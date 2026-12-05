# Resident emulator lifecycle, ABI 1

A trusted direct-AV emulator can declare `integration.resident: true` together with `background: true`. Existing direct-AV qualification remains unchanged: only the installed system RetroArch identity currently receives raw AV ownership. This capability does not broaden that allowlist. The OS lifecycle is generic; it never loads a core or interprets emulator configuration.

A manifest may explicitly request the existing `activation.on_event: "system.storage.ready"` event and `integration.events: true`. Storage discovery and this event occur after the second confirmed refresh. `background` alone does not request startup. The owner's installation/activation authorization still applies.

On a background start, the managed entry receives `MP_APP_RESIDENT=1`. Descriptor 3 is a private sequence-packet control channel. Descriptor 4 is the existing shared SDK surface. No DRM/volume descriptor is granted and the emulator remains outside the graphical switcher. The process runs under the existing application account, cgroup, resource limits, bounded log supervisor and stop/restart policy. Idle resident apps require no SDK UI heartbeat.

Wire types append to session protocol version 1 in `native/session/protocol.h`; old client message numbers and library ABIs remain unchanged:

| Message | Direction | Fields |
|---|---|---|
| RESIDENT_READY | App to OS | a=0 or errno, b=prepared library count |
| RESIDENT_ACTIVATE | OS to app | serial=generation, c=path byte count, NUL-terminated relative library path at text; three SCM_RIGHTS descriptors in order: a new worker SDK channel, DRM, volume |
| RESIDENT_FINISHED | App to OS | matching serial, a=worker exit result |
| RESIDENT_CANCEL | OS to app | stop the active worker and preserve standby |

READY/FINISHED/CANCEL use MP_PACKET_HEADER bytes. ACTIVATE uses exactly offsetof(text)+c+1 bytes, with c from 0 through 511. An empty path opens the ordinary standalone menu. Validate message magic/version/length/truncation and descriptor count, close rejected descriptors, and never trust an unbounded path. The OS validates requested ROM access before granting activation. The package resolves the core and effective config.

The host retains its control channel. The worker receives its own SDK channel at descriptor 3, shared surface at 4, DRM at 6 and volume at 7. This prevents the host from consuming input, focus or heartbeat traffic. Only a focused active worker owns AV. The host and worker remain in the same managed cgroup. The host must signal completion after reaping the worker. Completion restores Home and revokes AV while keeping the host asleep. `minpocket-sessionctl standby ID` ends the worker; ordinary `stop ID` stops the complete managed app.

Standby does not count as an executing emulator. Existing single-emulator enforcement applies while a worker is active or suspended. Existing foreground priorities must reach the prepared host before it forks. Suspended gameplay retains the existing focus/input release and freeze policy.

RetroArch's example implementation is `minpocket-retroarch/backend/minpocket-resident.inc`, with `package/warm-arguments.sh` and `package/warm-cores.txt`. It prepares only library code and forks before any SDL/core/AV initialization. It verifies one host thread before forking. Worker mutations remain private to the worker. A preparation failure ends standby and permits a normal foreground launch; a pending launch retries through the ordinary path. Never fork an initialized multithreaded graphics engine.

Tests: native session policy/SCM_RIGHTS checks, native package capability checks, and RetroArch `tests/resident.py` (real synthetic forks, clean worker state, descriptor rejection, cancellation, missing libraries and constructor thread refusal). This is a native lifecycle extension, not a new Clay component or replacement UI toolkit.
