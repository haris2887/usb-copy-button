# On-device test plan

Run these on the QNAP TS-464 (or any IT8528 QNAP running Unraid) over SSH as root. Nothing in this plan has been executed yet except the raw button read (see `HARDWARE-FINDINGS.md`). Record the result of every step; failures here are expected to find real bugs.

While testing, keep an eye on the fan speed and temperatures in the Unraid dashboard.

## 0. Prerequisites

```bash
uname -r
lsmod | grep -i qnap
ls -l /usr/lib/libuLinux_hal.so /dev/qnap-ec
ls /mnt/disks/
```

Expected: a kernel version, `qnap_ec` listed, both files present. The QNAP-EC plugin and the Unassigned Devices plugin must be installed. For the handler tests, a small USB stick must be plugged into the front port and mounted by Unassigned Devices (check the Main tab).

Create a destination share for tests, for example a share called `backups`, so that `/mnt/user/backups` exists.

## 1. Local sources for installs before the first GitHub release

Until there is a published tag, `SRC_URL` and `BIN_URL` point to a repository that does not exist yet, so the plugin must find the source on the flash drive. Put the repo's `src/usbbtn.c` there:

```bash
mkdir -p /boot/config/plugins/usb-copy-button/src
cp /path/to/your/copy/of/usbbtn.c /boot/config/plugins/usb-copy-button/src/usbbtn.c
```

Copy the plugin file to `/boot/config/plugins/usb-copy-button.plg` (use `scp`).

## 2. Install, with Docker running and no checksum (tests the Docker fallback)

```bash
plugin install /boot/config/plugins/usb-copy-button.plg
```

Expected messages in order:

- "No checksum is configured for a prebuilt binary, skipping the download"
- "No local C compiler found, skipping the native build"
- "Building in a temporary Debian container (needs internet access)"
- "Watcher ready (built in Docker)"
- "Self-test passed: probe ok, button state 0" (and "Watcher started" if the array is running)

Check:

```bash
pgrep -x usbbtn
ls -l /boot/config/plugins/usb-copy-button/
cat /boot/config/plugins/usb-copy-button/usbbtn.how
grep -E 'usbbtn|usb-copy' /var/log/syslog | tail -n 20
```

## 3. Probe and version by hand

```bash
/usr/local/bin/usbbtn --version
/usr/local/bin/usbbtn --probe
```

Expected: `usbbtn <version>` and `probe ok, button state 0`.

## 4. Button press without a USB drive

Stop the plugin's watcher and run it in the foreground for visibility:

```bash
/usr/local/emhttp/plugins/usb-copy-button/scripts/rc.usbbtn stop
/usr/local/bin/usbbtn /usr/local/emhttp/plugins/usb-copy-button/scripts/on-press.sh &
sleep 2
```

Press the button once, then:

```bash
grep -E 'usbbtn|usb-copy' /var/log/syslog | tail -n 10
```

Expected: "button pressed, started handler", then "USB copy: nothing to copy" (warning notification in the Unraid UI) when no drive is mounted, then "handler finished, exit status 0".

## 5. Button press with a USB drive

With a stick mounted by Unassigned Devices, press the button. Verify:

```bash
ls -la /mnt/user/backups/usb-copy/
```

Expected: a folder named after the stick's mount label, containing the stick's files, owned by `nobody:users`. An Unraid notification "USB copy finished". Press again: only new or changed files copy. Press repeatedly and quickly: the second press while a copy runs is logged as ignored.

Also test: a large copy (the lock and the "ignored" path), a stick with spaces in its label, an NTFS or exFAT stick, and two sticks at once.

## 6. Handler safety checks

Edit `DEST_BASE` in `/boot/config/plugins/usb-copy-button/usb-copy-button.cfg` to each of these, press the button, and confirm the alert notification and that nothing was created:

- `/tmp/x` (not under /mnt)
- `/mnt/user/../etc` (contains `..`)
- `/mnt/user/doesnotexist/usb` (top-level folder missing)

Restore the value afterwards.

## 7. Failure handling of `rc.usbbtn`

Each should print a clear message and not start the service:

- Disable the service in the cfg (`SERVICE="disable"`), run `rc.usbbtn start`.
- Rename the library temporarily (`mv /usr/lib/libuLinux_hal.so /usr/lib/libuLinux_hal.so.bak`), run `rc.usbbtn start`, rename it back.
- Remove the cached binary and stop Docker, then run `rc.usbbtn build force`: expect the three remedies message.
- Replace the cached binary with a garbage file (`echo junk > /boot/config/plugins/usb-copy-button/usbbtn`) and run `rc.usbbtn start`: expect "does not run on this system" and a rebuild.
- Unload the driver only if you are sure how to restore fan control (this affects cooling): otherwise skip it.

## 8. Checksum path (needs a real release)

After publishing a release and pasting its SHA-256 into the plugin:

- Install on a machine with no Docker and no gcc: expect "Downloading the prebuilt watcher" then "Watcher ready (prebuilt download)".
- Change one character of the hash in the plugin file and reinstall: expect "Checksum mismatch ... discarding it" and then the fallbacks.

## 9. Settings page

Open Settings, Utilities, USB Copy Button in the Unraid UI. Check that the status fields are right, change the destination and click Apply, and verify the `.cfg` changed and the watcher restarted. If Apply does not save, the markup around `/update.php` needs fixing.

## 10. Array stop and start, reboot

- Stop the array: expect the watcher to stop (`pgrep -x usbbtn` prints nothing). Start it: expect it to start again.
- Reboot the NAS: expect the watcher to start after the array comes up, using the cached binary (no download or build messages).

## 11. Soak test

Leave it running for several days. Watch fan RPM, temperatures, and syslog for `button read failed` warnings.

## 12. Uninstall and reinstall

```bash
plugin remove usb-copy-button.plg
ls /boot/config/plugins/usb-copy-button/
pgrep -x usbbtn
```

Expected: the watcher is gone, only `usb-copy-button.cfg` remains in that folder. Reinstalling should reuse the saved settings.

## Pre-release static checks (on a workstation)

```bash
xmllint --noout usb-copy-button.plg
gcc -O2 -Wall -Wextra -rdynamic -DUSBBTN_VERSION='"test"' -o /tmp/usbbtn-test src/usbbtn.c -ldl
/tmp/usbbtn-test --version
```

Extract the embedded shell scripts from the `.plg` and run `shellcheck` on them if it is available. The scripts are inside `CDATA` sections, so they have to be extracted first.
