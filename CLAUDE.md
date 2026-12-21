# CLAUDE.md: usb-copy-button

Read this first. It is the entry point; the details live in `docs/`.

## What this project is

An Unraid plugin that makes the **front-panel USB copy button** of QNAP NAS units work when the unit runs Unraid instead of QTS. Pressing the button runs the user's own script (the main function; typically a restic backup of the USB drive, with the exit code and last output shown as an Unraid notification), or optionally copies every USB drive that Unassigned Devices has mounted into a configurable share (direction USB to NAS, incremental, nothing is ever deleted).

The maintainer wants to **distribute it widely** (Unraid Community Applications). That drives the priorities: simple install for people who are not developers, no compiler or Docker needed on end-user machines, clear error messages, and conservative handling of hardware we have not tested.

Origin: the project was developed in a long chat session (reverse engineering, then a working proof of concept, then the plugin). Everything the chat established is written down in `docs/`. There is no other source of history.

## Status (2026-12-21)

- **Verified on real hardware (QNAP TS-464):** reading the button through QNAP's own library function `ec_sys_get_usb_button`. Output went 0 to 1 on press and back to 0 on release, including quick taps, polled every 250 ms.
- **Also verified on the TS-464 (2026-12-18 to 2026-12-21 test run):** the full watcher loop and handler spawn, `--version` and `--probe`, the Docker build fallback, the built-in copy (vfat stick, incremental, overlap guard, ownership), the destination safety checks, `rc.usbbtn` failure handling, the settings page Apply, remove and reinstall. Results are in `docs/STATUS-AND-NEXT-STEPS.md`.
- **Verified on the TS-464 (2026-12-21):** script mode (`MODE="script"`, the main function) steps 13a to 13e and 13g: success, overlap, failure exit code, bad path, no drive (Yes and No), switching back to the built-in copy, and the new settings fields. Not yet run: 13f with the real restic script.
- **Written but not run on hardware:** array stop/start and reboot behaviour, the prebuilt-download path, the GitHub Actions workflow, NTFS and exFAT sticks, two sticks at once. Treat these as untested until `docs/TESTING.md` (steps 8, 10, 13f) has been walked through.
- Details and the ordered to-do list: `docs/STATUS-AND-NEXT-STEPS.md`.

## Repository layout

```
CLAUDE.md                      this file
README.md                      user-facing readme (draft)
index.html                     single-file landing page for GitHub Pages (serve from main, root folder); .nojekyll keeps Pages from processing it
usb-copy-button.plg            the Unraid plugin; scripts and the settings page are embedded inline
src/usbbtn.c                   the watcher daemon (C, libc and libdl only)
.github/workflows/release.yml  builds the prebuilt binary and publishes a release on tag push
docs/HARDWARE-FINDINGS.md      reverse-engineering evidence and how the hardware path works
docs/ARCHITECTURE.md           how the plugin works, file by file, install and boot flow
docs/DECISIONS.md              design decisions, alternatives rejected, dead ends
docs/TESTING.md                on-device test plan with exact commands
docs/STATUS-AND-NEXT-STEPS.md  tested vs untested, known risks, roadmap, release procedure
```

The repository is `haris2887/usb-copy-button` (public). The `author` and `repo` entities in `usb-copy-button.plg` are set to it.

## The essential technical facts

1. The button is **not** visible to Linux as an input device, uevent or interrupt. The IT8528 embedded controller (EC) owns it and it has to be polled.
2. The stock Unraid driver for this chip (Stonyx `qnap-ec`, shipped by ich777's QNAP-EC plugin) only exposes fans and temperatures through hwmon. It has no button support.
3. QNAP's closed library `libuLinux_hal.so` (installed to `/usr/lib/` by the QNAP-EC plugin) is **not stripped** and exports `ec_sys_get_usb_button(int *out)`. It reads EC page `0x01`, register `0x43`, bit `0x04`, and writes 1 to `*out` when the bit is set. It returns 0 on success and -1 on error. It needs `iopl(3)` (so root) and 18 `Ini_Conf_*` functions provided by the host program. Our watcher provides do-nothing stubs for them because we call the EC function directly and bypass the dispatcher that would use them.
4. The watcher polls every 200 ms, detects a 0 to 1 edge, and runs the handler script in a child process (with I/O privilege dropped). It ignores presses while a copy is still running.
5. The compiled binary depends only on glibc, not on the kernel version, so **one prebuilt binary works for all Unraid versions**. That is what makes mass distribution practical. See `docs/ARCHITECTURE.md` for the fallback chain.

Full evidence, disassembly findings and symbol lists: `docs/HARDWARE-FINDINGS.md`.

## Hard safety rules (hardware)

These exist because the library talks directly to the embedded controller that also runs the fan.

- Only call `ec_sys_get_usb_button`. Do **not** call any other function in `libuLinux_hal.so` until its signature has been established from disassembly. Wrong arguments can crash the caller or misbehave on the controller.
- **Never call setters** (`*_set_*`, `HM_Set_*`, `HAL_MB_Set_*`). Read-only getters only.
- Never run `/usr/bin/qnap-ec` (the QNAP-EC helper) by hand. The kernel module launches it on demand.
- Do not raise the polling rate above the current 5 Hz without a reason and a test on real hardware. Watch fan speed and temperatures during tests.
- Do not use the `sio_`, `soc_` or other variants of the button function. Only the EC path has been verified, and other paths would poke different I/O ports.
- **Never ship or redistribute QNAP's `libuLinux_hal.so`.** It is proprietary. The plugin depends on the QNAP-EC plugin to provide it.

## Environment notes

- The target is Unraid, which is Slackware-based. A stock Unraid has **no gcc, python, nm, objdump, strings, strace or gdb**. Analysis and builds were done in throwaway Docker containers (`debian:stable-slim`) on the NAS.
- Claude Code most likely runs on the maintainer's workstation, not on the NAS. Anything that needs the hardware (the button, `lsmod`, `/dev/qnap-ec`, the Unraid UI) has to be run by the maintainer over SSH or in the browser, with the output pasted back. Ask for exact commands to run and say what output you expect.
- Test hardware: QNAP TS-464 (Intel Celeron N5095), kernel `6.12.90-Unraid`, QNAP-EC plugin with `qnap_ec` module version 1.1.2, Unassigned Devices plugin for mounting USB drives.
- In the sandbox where this repo was drafted, `gcc` and `xmllint` exist. On a workstation you can compile `src/usbbtn.c` to check syntax, but `--probe` and the watcher will fail without the QNAP library, which is expected.

## Useful commands

Compile locally (syntax check; works on any x86-64 Linux with glibc):

```bash
gcc -O2 -Wall -rdynamic -DUSBBTN_VERSION='"dev"' -o usbbtn src/usbbtn.c -ldl
./usbbtn --version
```

Build the way CI does it (Debian 12, glibc 2.36):

```bash
docker run --rm -v "$PWD":/src -w /src debian:bookworm-slim bash -c "DEBIAN_FRONTEND=noninteractive apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq gcc libc6-dev && gcc -O2 -Wall -rdynamic -DUSBBTN_VERSION='\"dev\"' -o usbbtn-x86_64 src/usbbtn.c -ldl && ./usbbtn-x86_64 --version"
```

Check that the plugin file is well-formed XML:

```bash
xmllint --noout usb-copy-button.plg
```

On the NAS, install and inspect:

```bash
plugin install /boot/config/plugins/usb-copy-button.plg
grep -E 'usbbtn|usb-copy' /var/log/syslog | tail -n 30
/usr/local/emhttp/plugins/usb-copy-button/scripts/rc.usbbtn status
```

## Conventions

- **Always show complete files and configuration blocks.** The maintainer's standing preference: no "repeat this block", no elided sections, no "..." placeholders in code or config.
- Be honest about what is verified. Anything not run on the hardware is called untested. Do not claim a feature works because the code looks right.
- Keep the C code dependency-free (libc and libdl only) and keep the `Ini_Conf_*` stubs.
- Error messages in `rc.usbbtn` must say what happened and what the user should do next. End users are not developers.
- Scripts embedded in the `.plg` use `<![CDATA[ ... ]]>`. Never put the sequence `]]>` inside embedded script text.
- When you change `src/usbbtn.c`, bump `version` in the `.plg` so `rc.usbbtn` rebuilds (the cached binary is keyed on the version stamp).

## Where to start

`docs/STATUS-AND-NEXT-STEPS.md`, section "Next steps". The first job is to run the on-device test plan in `docs/TESTING.md`, because most of the code has never executed.
