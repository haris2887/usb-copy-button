# Decisions, alternatives and dead ends

The reasoning behind the design, in the order it happened. Useful when someone asks "why not just...".

## Decisions taken

### 1. Poll QNAP's own library instead of writing a kernel driver

**Chosen:** a small userspace daemon that `dlopen`s `libuLinux_hal.so` and calls `ec_sys_get_usb_button`.
**Why:** the library is not stripped, the function has a trivial signature, and the QNAP-EC plugin already installs the library and the kernel module that make EC access work. No kernel headers, no per-kernel rebuilds.
**Cost:** depends on a proprietary library we cannot redistribute, and on the library's behaviour on each model.

### 2. Call `ec_sys_get_usb_button` directly, bypass `se_sys_get_usb_button`

**Why:** the `se_` dispatcher reads an enclosure id through `Ini_Conf_Get_Field`, which on Unraid has no `/etc/hal.conf` behind it. The helper that ships with QNAP-EC fakes exactly one answer. Skipping the dispatcher removes the need to emulate the config store.
**Cost:** hardcodes the EC path, which is verified only on the TS-464. Hence the hardware self-test and the "tested on TS-464" labelling.

### 3. Provide `Ini_Conf_*` stubs that return -1

The library imports 18 of these from its host program. We never reach code that uses them on the EC button path, so stubs that fail safely are enough. The binary is linked with `-rdynamic` so the library can resolve them.

### 4. Edge detection and non-overlapping handlers

Trigger on a 0 to 1 transition only (never on level), spawn the handler in a child, ignore presses while a child runs, and take an `flock` inside the handler as a second guard. A held button or a bouncing press cannot start parallel copies.

### 5. Copy direction USB to NAS, incremental, never delete

The behaviour of QNAP's original button for a USB drive. `rsync` without `--delete`, USB drive only read. Direction "NAS to USB" was offered as a future option and not built.

### 6. Rely on Unassigned Devices for mounting

The handler copies whatever is already mounted under `/mnt/disks`. Mounting logic is a lot of code with many edge cases (filesystems, auto-mount settings), and Unassigned Devices already does it. **Open question:** whether the handler should mount unmounted USB drives itself. See `STATUS-AND-NEXT-STEPS.md`.

### 7. Only copy from USB-attached disks

The handler checks that the parent disk's sysfs path contains `/usb`. Prevents a mounted internal disk under `/mnt/disks` from being copied by mistake.

### 8. Destination safety checks

Must be under `/mnt/`, no `..`, and the first three path components must already exist, so a typo in the settings can never create a new top-level share.

### 9. Plugin, not User Scripts

Started as a User Scripts "at array start" job with files on the flash drive. Converted to a real plugin for packaging, settings UI, array start and stop hooks, and clean uninstall.

### 10. Distribution: prebuilt binary with a pinned SHA-256, compile only as fallback

**Problem:** the first plugin version built the binary on the user's NAS with Docker, which fails when Docker is stopped (it is not running yet at boot) or not installed, and needs internet access.
**Chosen:** GitHub Actions builds the binary on Debian 12 (glibc 2.36, older than a current Debian so it runs on older systems) and publishes it as a release asset. The `.plg` pins the SHA-256. Install tries: cached binary, verified download, local `gcc`, Docker, then prints three clear remedies. Every candidate must pass `--version` before it is accepted.
**Why the pinned hash:** the plugin runs a root binary that touches the embedded controller. Integrity matters more than convenience.

### 11. Never ship QNAP's library

Proprietary. The plugin refuses to start with a clear message if `qnap_ec` is not loaded or the library is missing, and points to the QNAP-EC plugin.

### 12. Gate on hardware and fail closed

Start requires: `qnap_ec` loaded, library present, binary runs, and `--probe` succeeds. On any failure the service does not start and says why. Only the EC path is used. The label for users is "tested on TS-464; other IT8528 models may work, please report".

### 13. Poll at 200 ms

Fast enough to catch a short tap (a 250 ms poll caught every press in the proof of concept), slow enough to keep the extra load on the controller small. Not tuned further.

### 14. Running the user's own script is the main function

The maintainer's real use case is a restic backup of a USB hard disk to the NAS, with the result shown in the Unraid notification area. The plugin therefore does not need to implement backup logic itself: the button starts a user-provided script and reports its exit code and last output lines. The built-in rsync copy stays as a second mode for people with no script.

- Mode is an explicit setting (`MODE`), not "copy unless a script path is set", so what the button will do is always visible on the settings page. The default is `copy` so a fresh install does something useful without a script.
- The script gets the USB mount points as arguments, so it does not need its own drive detection. Only USB-attached drives are passed (decision 7 still applies).
- A script on `/boot` cannot be made executable (FAT), so a non-executable script is run with `bash`; an executable one runs as it is so its `#!` line is honoured.
- By default the script is not started when no USB drive is mounted (`SCRIPT_NEEDS_USB`), because a backup that expects a drive would only fail. It can be turned off for scripts that do not need one.
- The script runs as root, like the rest of the plugin. This is stated in the README.
- Notification text is built from script output, so characters that could break the notification or inject markup are stripped.

## Alternatives not taken

- **Unassigned Devices script on USB plug-in (no button at all).** Recommended early as a ten-minute fallback: copy on mount instead of on press. It works without any hardware access. Not what the maintainer wanted, but still a valid fallback and could become an optional mode.
- **`qnap8528` kernel module** (https://github.com/0xgiddi/qnap8528). Its feature list claims copy, reset and chassis buttons as kernel input events plus LED control, which would be the "proper" solution (a real input device). Not tried because: TS-464 support is unverified, it must be built against the exact Unraid kernel (the usual route is ich777's Unraid Kernel Helper container, and no ready-made Unraid plugin was found), and it very likely conflicts with `qnap_ec` since both drive the same chip, which would mean losing Dynamix Auto Fan control while testing.
- **Reading the button through the `qnap_ec` module/sysfs.** Not possible: the driver exposes only fans and temperatures.
- **A proper kernel input driver written from scratch.** Much more work than a polling daemon for one button.
- **A `.txz` package instead of inline files.** The usual form for polished Unraid plugins. Deferred, see roadmap.

## Dead ends and corrections made during the chat

- First assumption was that the QNAP-EC plugin might expose buttons or LEDs. It does not. The plugin's own documentation only mentions fan speeds, temperatures and PWM.
- The interrupt-counter test was invalid (no button press between the snapshots) and was not repeated.
- Listing the button strings of the library with `grep` gave function names but not signatures. Disassembly gave the signature. Call nothing without that.
- An early Docker command lost its output because the paste was cut. Repeating the command fixed it. Not a project issue, but explains why commands in the docs are printed in full.
- A stray `EOF` line was included at the end of the first User Scripts startup script. It belongs only in shell heredocs. That script is superseded by the plugin.
- A first plugin version relied on Docker at install and had no failure handling. Replaced by the fallback chain above.
