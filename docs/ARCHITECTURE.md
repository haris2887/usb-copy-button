# Architecture

How the plugin is put together and what happens at install, boot and button press. Status of each part is in `STATUS-AND-NEXT-STEPS.md`; none of the pieces below except the raw button read has been run on hardware yet.

## Components

```
Unraid UI (Settings, USB Copy Button)    USBCopyButton.page, writes the .cfg, runs apply.sh
        |
        v
rc.usbbtn   start | stop | restart | build [force] | status
        |  starts
        v
usbbtn (C daemon, root, iopl(3))  -- polls every 200 ms -->  libuLinux_hal.so : ec_sys_get_usb_button()
        |  on a 0 -> 1 edge, fork + exec (I/O privilege dropped in the child)
        v
on-press.sh   MODE=script: run the user's script with the USB mount points as arguments, then notify with its exit code
              MODE=copy:   rsync each mounted USB drive to <DEST_BASE>/<mount label>, then notify
```

Dependencies the plugin does not ship: the QNAP-EC plugin (provides the `qnap_ec` kernel module and `/usr/lib/libuLinux_hal.so`) and the Unassigned Devices plugin (mounts USB drives under `/mnt/disks`).

## Files

On the flash drive (persistent), `/boot/config/plugins/usb-copy-button/`:

| File | Purpose |
| --- | --- |
| `usb-copy-button.cfg` | User settings: `SERVICE` (`enable` or `disable`), `MODE` (`script` or `copy`, default `copy`), `SCRIPT_PATH`, `SCRIPT_NEEDS_USB` (`yes` or `no`, default `yes`) and `DEST_BASE` (default `/mnt/user/backups/usb-copy`, used by the built-in copy only). Created at install if missing, kept on uninstall. A key that is missing (for example in a `.cfg` from an older version) falls back to its default. |
| `release.info` | Written by the plugin from its entities. Holds `VERSION`, `BIN_URL`, `BIN_SHA256`, `SRC_URL`. Read by `rc.usbbtn`. |
| `src/usbbtn.c` | Watcher source, downloaded from `SRC_URL` (or placed by hand for local testing). Used only by the compile fallbacks. |
| `usbbtn` | The cached watcher binary. |
| `usbbtn.stamp` | The plugin version the cached binary belongs to. A mismatch triggers a fresh build or download. |
| `usbbtn.how` | How the cached binary was obtained (prebuilt download, built locally, built in Docker). Shown on the settings page. |

In RAM (recreated from the `.plg` on every boot), under `/usr/local/emhttp/plugins/usb-copy-button/`:

| File | Purpose |
| --- | --- |
| `scripts/rc.usbbtn` | Service control and the binary acquisition logic. |
| `scripts/apply.sh` | Runs `rc.usbbtn restart` after the settings page saves. |
| `scripts/on-press.sh` | The button handler. |
| `event/started` | Unraid event hook, runs `rc.usbbtn start` when the array starts. |
| `event/stopping_svcs` | Unraid event hook, runs `rc.usbbtn stop` when the array stops. |
| `USBCopyButton.page` | The settings page. |

Other runtime paths: `/usr/local/bin/usbbtn` (copy of the cached binary that actually runs), `/var/run/usbbtn.lock` (single-instance lock for the daemon), `/var/run/usb-copy.lock` (single-run lock for the handler), `/tmp/usb-copy-button-build/` (scratch space for builds).

## Install flow (`plugin install usb-copy-button.plg`)

1. Unraid writes all the `<FILE>` entries (scripts, page, hooks, `release.info`).
2. The install script (`<FILE Run="/bin/bash">`) makes the directories, makes the scripts executable, creates the default `.cfg` if missing, then runs `rc.usbbtn build`.
3. `rc.usbbtn build` obtains the binary, trying in order and stopping at the first success:
   1. **Reuse** the cached binary if its stamp equals the current plugin version (skipped when run with `force`).
   2. **Prebuilt download** from `BIN_URL`, only if `BIN_SHA256` is set (not `none`) and the downloaded file's SHA-256 matches. A mismatch discards the file.
   3. **Local compile** with `gcc`, if one exists, from `src/usbbtn.c` (downloaded from `SRC_URL`, or the copy already on the flash drive if the download fails).
   4. **Docker build** in a temporary `debian:bookworm-slim` container, if Docker is installed and running.
   5. Otherwise print three actionable options and exit with an error. The plugin stays installed but inert.
   Every candidate binary must pass `--version` (run with a 5 second timeout) before it is accepted, so a binary that cannot execute on this system never becomes the cached one.
4. If the array is already started, the install script runs `rc.usbbtn start`.

## Start flow (`rc.usbbtn start`)

Each check prints and logs a specific message and aborts the start if it fails:

1. `SERVICE` must be `enable`.
2. The `qnap_ec` kernel module must be loaded (`lsmod`).
3. `/usr/lib/libuLinux_hal.so` must exist.
4. Not already running.
5. A cached binary must exist (otherwise `build` is tried), and it must pass `--version` (otherwise a forced rebuild is tried).
6. `usbbtn --probe` must succeed. The probe loads the library, resolves `ec_sys_get_usb_button`, raises I/O privilege, and does one read. Exit codes: 2 library missing, 3 symbol missing, 4 `iopl` refused, 5 the controller read failed. On failure the service does not start and the message says the model may be unsupported.
7. Launch `nohup usbbtn <handler>` in the background and verify it is running.

## The watcher (`src/usbbtn.c`)

- Modes: `--version` (print and exit), `--probe` (hardware self-test), or `[handler-path]` (run the daemon, default handler path is the plugin's `on-press.sh`).
- Single instance through `flock` on `/var/run/usbbtn.lock`.
- Loads `/usr/lib/libuLinux_hal.so` with `dlopen`, resolves `ec_sys_get_usb_button` with `dlsym`, calls `iopl(3)`.
- Every 200 ms: reap the finished handler child if any, read the button, and on a 0 to 1 transition spawn the handler (unless one is still running, in which case log and ignore). The child calls `iopl(0)` first, then `exec`s `bash <handler>`.
- Read failures are logged to syslog (tag `usbbtn`) once per 300 failures so a broken controller cannot flood the log.
- Handles `SIGTERM` and `SIGINT` for a clean stop.
- The `Ini_Conf_*` stubs must stay. The binary is linked with `-rdynamic` so the library can resolve them.

## The handler (`on-press.sh`)

- Takes the single-run `flock` on `/var/run/usb-copy.lock` first, then reads `MODE` from the `.cfg` and runs `run_script` or `run_copy`. An unknown mode raises an alert and does nothing.
- `find_usb_mounts` is shared by both modes: it iterates `/mnt/disks/*/`, which is where Unassigned Devices mounts drives, finds the backing device and its parent disk, and **keeps only disks whose sysfs path contains `/usb`**, so internal SATA and NVMe drives are never touched.

### Script mode (`MODE="script"`)

- `SCRIPT_PATH` must be an absolute path to an existing file, otherwise an alert notification is sent and nothing runs.
- With `SCRIPT_NEEDS_USB="yes"` and no USB drive mounted, the script is not started and a warning notification is sent.
- The script gets the mount points as arguments and as `USB_MOUNTS` (newline separated). It runs directly if it is executable, otherwise through `bash`. It runs with the handler's lock descriptor closed and with no stdin.
- Output (stdout and stderr) goes to `/var/log/usb-copy-script.log`; the previous log is kept as `.log.1`.
- Notifications: "USB script started" (normal), then "USB script finished" (normal, exit code 0) or "USB script failed" (alert, any other code). The text has the exit code, the run time and the last five output lines, with `< > & " \` and backtick characters removed, cut to 400 characters. The handler exits with the script's exit code, which the watcher logs.
- Syslog (tag `usb-copy`): what was run, and the exit code and duration.

### Built-in copy mode (`MODE="copy"`)

- Reads `DEST_BASE` from the `.cfg`.
- **Destination safety:** must start with `/mnt/`, must not contain `..`, and its first three path components (for example `/mnt/user/backups`) must already exist. This prevents a typo from creating a new share.
- Copies every drive that `find_usb_mounts` returns.
- Creates `DEST_BASE` itself if it is missing and gives it to `nobody:users`, so the folder is not left owned by root.
- Destination per drive: `<DEST_BASE>/<mount directory name>`.
- `rsync -rt --modify-window=2 --no-perms --no-owner --no-group` with excludes for `System Volume Information`, `$RECYCLE.BIN` and `.Trash-*`. No `--delete`: the NAS copy only grows. The source is only read.
- Afterwards sets ownership `nobody:users` and permissions `u=rwX,g=rwX,o=rX`, runs `sync`, and sends an Unraid notification (normal, warning for "nothing to copy", alert for failures). "Nothing to copy" is also written to the system log.
- Logs through `logger` with the tag `usb-copy`.

## Settings page

`USBCopyButton.page` (menu section Utilities, so it appears under Settings, Utilities). It shows: watcher running or stopped, how the binary was obtained, whether the `qnap_ec` module is loaded, whether the library is present, a service enable/disable select, the mode select (run my own script, or built-in copy), the script path with a "file found" check, the "only run when a USB drive is mounted" select, the destination folder field (built-in copy only), and the last 15 syslog lines for tags `usbbtn` and `usb-copy`. Apply posts to `/update.php`, which writes the `.cfg` and runs `apply.sh`. Verified on the TS-464 for the service and destination fields; the mode and script fields are new and untested in the UI.

## Uninstall

Stops the watcher and removes the RAM files, `/usr/local/bin/usbbtn`, the source, the cached binary, the stamp, the `how` file and `release.info`. The user's `.cfg` is kept.

## Release pipeline

`.github/workflows/release.yml` runs on a pushed tag matching `v*`. It builds `src/usbbtn.c` in a `debian:bookworm-slim` container with the version taken from the tag, runs `--version` on the result, writes the SHA-256, prints it in the run summary, and creates a GitHub release with the binary and the checksum file as assets. A maintainer then pastes the hash into the `binsha256` entity of the `.plg`. See `STATUS-AND-NEXT-STEPS.md` for the full procedure.

## Why the binary version is independent of the kernel

`usbbtn` is a normal userspace program that only links against glibc (`libc`, `libdl`) and loads QNAP's library at runtime. It never touches kernel headers or kernel interfaces beyond `iopl`, so unlike kernel module plugins it does not have to be rebuilt per Unraid release.
