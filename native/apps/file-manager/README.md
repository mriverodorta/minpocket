# File Manager

File Manager provides two independent panes for browsing primary storage and
mounted SD2 partitions. The desktop and MP1 front ends share the Clay layout
and content declarations in `browser.c`. The shared MinPocket SDK owns Clay contexts, generic rendering, forms and dialogs. Applications no longer define `CLAY_IMPLEMENTATION`.

| MP1 | macOS | Action |
|---|---|---|
| D-pad Up/Down | Up/Down | Move selection |
| D-pad Left/Right | Left/Right | Scroll a long selected name |
| L2/R2 | Page Up/Page Down | Jump one page |
| L1 / R1 | L / R | Focus the left or right pane |
| A | Return or A | Open a folder or inspect an entry |
| B | Escape, Delete, or B | Close a dialog, go to the parent, or confirm exit at a storage root |
| Select | Tab or S | Open Places for the active pane |
| X | X | Toggle the mark on the selected entry and advance |
| Y | Y | Open Actions for the active pane |
| Start | E | Open the exit confirmation |

## Games card

On the layout v2 storage, **Places** also lists **Games card**, the exFAT games partition.
`Roms` and `Bios` in Primary storage are views of the same partition. It is mounted read-only from boot,
so the card stays clean and is safe to remove. Choose **Make games card writable** in Places
before copying games to it. It stays writable until File Manager exits (or the device restarts).
If a copy is still running in File Transfers, it becomes read-only when that copy finishes. **Make games card read-only**
switches it back sooner.

Copies to exFAT or FAT storage replace characters those volumes reject (`" * : < > ? \ |`, control
characters, trailing dots or spaces) with `_`. File Transfers reports how many names it changed.

## Copies on the MP1

In File Manager, open a destination folder on writable storage in the other
pane. Mark up to 32 files or folders, or use the current selection. Open Actions,
choose **Copy to other pane**, and confirm. Folder copies include nested files and
empty folders. Each item appears under its final name after the worker finishes
copying it. When a destination name already exists, File Transfers pauses and
shows **Copy needs input** in the tray. Open File Transfers and use Left/Right
and A to choose:

- **Skip** keeps the existing item and continues the job.
- **Replace** puts the new copy in place of the existing item. For a folder,
  this also replaces the existing folder's contents.
- **Merge** appears when both items are folders. It preserves destination-only
  items and asks again for each conflict inside.

Skip is the default selection. Cancel removes the item currently being staged.
Items already published during a merge stay in the destination. Symbolic links and special files stop the
copy. A folder cannot be copied into itself or one of its descendants.

The **File Transfers** service starts on demand and shows progress in the status
bar. Confirming Exit closes File Manager and returns to Home. While a copy is
active, open **File Transfers** from Apps or the global switcher.
Press X and confirm with A to cancel. Completed items remain. The worker
removes the staged file or folder and clears the tray when it stops.
One copy job can run at a time. The desktop preview supports browsing and layout
testing.

## Build

Build the macOS preview from the repository root. It defaults to your home
directory when you omit the first directory argument.

```sh
make -C native/apps/file-manager OUT="$PWD/localdev/file-manager" desktop
localdev/file-manager/minpocket-file-manager /path/to/primary /path/to/secondary
```

For the MP1, use the Buildroot AArch64 musl compiler and both MinPocket SDK libraries.

```sh
make -C native/apps/file-manager CC=aarch64-buildroot-linux-musl-gcc \
  OUT="$PWD/localdev/file-manager" SDK=/path/to/sdk/lib package
```

Install `File-Transfers.app` and `File-Manager.app` with the MinPocket app
manager. File Manager requires MinPocket SDK 1.1.4-r1 and MinPocket UI 1.5.0-r1 or later.
The device client attaches PocketKeys once. The shared SDK captures keyboard
buttons, owns hold timers and clipboard requests, and paints the keyboard.
The client receives a generic modal-redraw event and the completed rename value.
The standalone desktop preview retains its host-specific input adapter.
Install the SDK runtime before the UI runtime when updating an older image.
The runtime, File Manager, and File Transfers load after boot.

## Removable storage

On the MP1, **Places** lists primary storage and SD2. Choose **Mount SD2** to
mount supported volumes read-write. SD1 exposes only Data. Choose **Eject SD2** to leave the card's
folders and request an unmount. Wait for the confirmation before removing the
card. If File Transfers or another app holds a file open, wait and retry.

## Rename with PocketKeys

Select an item in a writable folder and choose **Actions → Rename**. The keyboard
starts with the name selected. Tap L2 to keep the name and move the cursor to its
end. Press Start to save or B to cancel. A name conflict leaves the keyboard open
so you can change the name.

On macOS, use Return for A, Page Up and Page Down for L and R, and Space for R2.
Shift acts as L2. Use V for SEL, Ctrl+Return for Start, and Escape for B.
