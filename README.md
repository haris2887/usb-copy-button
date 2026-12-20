# USB Copy Button for Unraid on QNAP

Makes the front USB copy button of QNAP NAS units work under Unraid. Plug in a USB drive and press the button. The plugin then either runs **your own script** (for example a restic backup) or, if you prefer, copies the drive's contents to a share on your array.

> **Status: pre-release.** Tested only on the QNAP TS-464. The button reading, the watcher, the built-in copy, the settings page and install, reinstall and failure handling have been run on that unit. Script mode, the reboot and array stop/start behaviour, and the prebuilt-download install path have not been tested on hardware yet. See `docs/STATUS-AND-NEXT-STEPS.md`.

## Requirements

- A QNAP NAS with the IT8528 embedded controller, running Unraid 6.12 or newer. Verified on the TS-464 only. Other models may work; please report results.
- The **QNAP-EC** plugin (it provides the kernel driver and QNAP's library, which this plugin uses but does not ship).
- The **Unassigned Devices** plugin, so that USB drives are mounted when you plug them in.

## Install

Plugins tab, Install Plugin, paste the plugin URL:

```
https://raw.githubusercontent.com/haris2887/usb-copy-button/main/usb-copy-button.plg
```

The plugin downloads a small prebuilt program and checks its checksum. No compiler or Docker is needed. If the download fails, it tries to build the program locally and tells you what to do if that is not possible either.

## Use

1. Plug a USB drive into the front port and wait until Unassigned Devices has mounted it.
2. Press the USB copy button.
3. The plugin does what the setting "When the button is pressed" says (see below) and reports the result as an Unraid notification.

### Mode: run my own script

Enter the full path of your script in the settings. When the button is pressed:

- The script is started with the mount point of every mounted USB drive as its arguments (`$1`, `$2`, ...). The same list is in the environment variable `USB_MOUNTS`, one path per line.
- If the script is executable it runs as it is (so its `#!` line is used). Otherwise it is run with `bash`, which also covers scripts stored on the flash drive, where files cannot be made executable.
- Everything the script prints is saved to `/var/log/usb-copy-script.log` (the previous run is kept as `.log.1`). This folder is in RAM and is cleared at reboot.
- You get a notification when it starts, and one when it ends. A finished script with exit code 0 gives a normal notification. Any other exit code gives an **alert** with the code and the last lines of output.
- By default the script only starts when at least one USB drive is mounted. Set "Only run the script when a USB drive is mounted" to No if your script does not need one.
- A second press while the script is still running is ignored.
- The script runs as root. Only point the setting at a script you trust.

Example script that backs up each USB drive with restic:

```bash
#!/bin/bash
# $@ = mount points of the USB drives
export RESTIC_REPOSITORY=/mnt/user/Backups/restic
export RESTIC_PASSWORD_FILE=/boot/config/restic-password
for drive in "$@"; do
  restic backup "$drive" --tag usb || exit 1
done
```

### Mode: built-in copy

Files are copied to `<destination>/<drive name>` (default destination `/mnt/user/backups/usb-copy`). The copy is incremental: a second press copies only new or changed files. Nothing is ever deleted from the NAS and the USB drive is only read. Share names on Unraid are case sensitive, so set the destination to match your share (for example `Backups` is not `backups`).

## Settings

Settings, Utilities, USB Copy Button: enable or disable the service, choose what the button does, set the script path, set the destination folder for the built-in copy, and see whether the driver and library were found and what the watcher has logged recently. The built-in copy's destination must start with `/mnt/`, and its first three path components (for example `/mnt/user/backups`) must already exist, so a typo can never create a new share.

## If it does not start

The settings page and the system log (search for `usbbtn` and `usb-copy`) say why. Typical causes: the QNAP-EC plugin is not installed or did not detect your controller, the QNAP library is missing, or the self-test failed on your model.

## Safety

The plugin reads one status register of the NAS's embedded controller through QNAP's own library. It does not write to the controller. It refuses to start if the self-test fails. If you see fan or temperature oddities after installing, disable the service in the settings and report it.

## Not affiliated with QNAP

This is an independent project. QNAP's library is not distributed here.
