# Network settings

The Settings Network category uses the shared Clay workspace and the SDK's shared keyboard. The launcher owns UI state; a private asynchronous worker performs scans, profile changes and connection checks without blocking rendering.

## Available controls

- **Wi-Fi** retains the existing system radio switch.
- **Available networks** performs a real RF scan, groups access points by SSID and security, and sorts by measured signal strength. Lists show twelve networks per page. Selecting a saved network uses its stored password; selecting a new network opens shared text entry.
- **Add network manually** accepts a case-sensitive SSID, Open or WPA/WPA2 Personal security, and a masked password. Hidden networks use active SSID probing. A profile can be saved without changing the current connection.
- **Saved networks** supports connection, automatic connection, priority, password replacement and confirmed removal. Failed password replacement restores the previous connection and does not replace its stored profile.
- **Connection details** shows actual association, network, security, RSSI, IPv4 address, gateway, DNS and device name. **Connection diagnostics** is nested here. It separately checks association, gateway ARP, configured DNS, and an HTTP 204 response from `connectivitycheck.gstatic.com`. These external checks run only when selected.
- **Device name** accepts 1–63 lowercase letters, digits or hyphens, without leading or trailing hyphens.
- **IP and DNS** supports DHCP, static IPv4 address/subnet prefix/gateway, and manual primary/optional secondary DNS. Static addressing requires manual DNS. Edits remain a draft until Apply. The shared confirmation reverts after eight seconds; the independent controller also rolls back after thirty seconds if its client exits or stops responding. Keep persists the configuration.
- **SSH** and **Wi-Fi sleep** retain their existing behavior. Ordinary Wi-Fi-off and association states do not produce SSH errors.

WEP, enterprise authentication and WPA3-only networks remain unsupported and appear as unavailable scan results. IPv6 configuration, proxy settings, file sharing and Bluetooth are outside this update.

## Protected persistence

Network configuration lives under `/var/lib/minpocket/applications/system-network/` on the existing ext4 application storage. The directory belongs to root with mode `0700`; profile, hostname and IP files use `0600`. Ordinary UID/GID 2000 applications cannot read passwords. Never store these files on the exFAT Settings directory: exFAT cannot enforce per-file ownership or permissions. The worker checks the protected filesystem before accepting changes and rejects unsafe profile files. Original private provisioning remains unchanged.

The private network controller can start before application storage mounts. It waits up to ten seconds for protected storage before starting Wi-Fi with saved profiles. A bounded fallback keeps private diagnostics available if mounting fails; subsequent storage readiness adopts persisted profiles and hostname. Runtime controller replacement adopts the current SSH listener without cycling the radio. Static address application stops only the owned DHCP client. Radio reconnection respects the saved address policy. Initial association applies that policy before waiting for a usable IPv4 connection. Initial local-link verification and a fifteen-second authenticated-without-address watchdog use the existing bounded DHCP renewal and radio recovery path. The tray reports Connecting until authentication and a usable IPv4 address both exist. SSH startup waits up to one second for its owned server, then terminates and reaps a failed candidate.

Password contents never appear in snapshots, command arguments or diagnostic output. Temporary request/profile buffers are erased. Shared keyboard help and shortcuts use the existing system keyboard configuration. No settings-specific keyboard input implementation exists.

## Checks

`native/tests/network-settings.c` covers validation, scan parsing, profile preservation, secure atomic persistence and asynchronous refresh state. `native/tests/network-ip.py` executes the production parser and controller rollback cases with synthetic commands. Device validation additionally covers real scanning, shared keyboard entry/help/cancellation, protected storage access, connection, hostname, profile management, DNS/static addressing, confirmation/rollback and radio reload. Private device evidence stays under `localdev/`.

UI runtime 1.12 adds the documented OS-host keyboard adapter. Applications continue to use `mp_keyboard_attach`; see the SDK README and `examples/os-keyboard.c`.

`native/tests/network-address.sh` checks saved-profile startup ordering, initial link verification, static-address startup ordering and the address-loss watchdog. `native/tests/network-ssh-start.sh` checks delayed SSH startup and failed-candidate cleanup.
