# USB Copy Button for Unraid on QNAP

Makes the front USB copy button of QNAP NAS units work under Unraid. Plug in a USB drive, press the button, and its contents are copied to a share on your array.

> **Status: draft, not yet released.** Tested only on the QNAP TS-464 so far, and only the raw button reading has been verified on hardware. See `docs/STATUS-AND-NEXT-STEPS.md`.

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
3. When the copy is done you get an Unraid notification.

Files are copied to `<destination>/<drive name>` (default destination `/mnt/user/backups/usb-copy`). The copy is incremental: a second press copies only new or changed files. Nothing is ever deleted from the NAS and the USB drive is only read.

## Settings

Settings, Utilities, USB Copy Button: enable or disable the service, set the destination folder, and see whether the driver and library were found and what the watcher has logged recently. The destination must start with `/mnt/`, and its first three path components (for example `/mnt/user/backups`) must already exist, so a typo can never create a new share.

## If it does not start

The settings page and the system log (search for `usbbtn` and `usb-copy`) say why. Typical causes: the QNAP-EC plugin is not installed or did not detect your controller, the QNAP library is missing, or the self-test failed on your model.

## Safety

The plugin reads one status register of the NAS's embedded controller through QNAP's own library. It does not write to the controller. It refuses to start if the self-test fails. If you see fan or temperature oddities after installing, disable the service in the settings and report it.

## Not affiliated with QNAP

This is an independent project. QNAP's library is not distributed here.
