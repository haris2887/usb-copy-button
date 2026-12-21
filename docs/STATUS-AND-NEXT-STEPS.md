# Status and next steps

State as of 2026-12-21. The first on-device test run on the TS-464 took place 2026-12-18 to 2026-12-21 (see "Hardware test results" below).

## What has actually been verified

| Item | Status |
| --- | --- |
| Button not visible as input device, uevent or interrupt on TS-464 | Verified |
| `qnap_ec` driver exposes only fans and temperatures | Verified |
| `libuLinux_hal.so` exports `ec_sys_get_usb_button` and has no unresolved dependencies beyond libc, libdl, librt and the `Ini_Conf_*` set | Verified (`nm`, `ldd`) |
| `ec_sys_get_usb_button(int *)` signature and behaviour | Read from disassembly, confirmed by test |
| Calling it from a small C program (with `Ini_Conf_*` stubs, `iopl(3)`, `-rdynamic`) returns 1 on press and 0 on release | **Verified on the TS-464** |
| A binary built in `debian:stable-slim` runs on the Unraid host (glibc compatible) | Verified |

## Hardware test results (TS-464, kernel 6.12.90-Unraid, 2026-12-18 to 2026-12-21)

Follows `TESTING.md`. Version under test: 2026.12.18, except where noted.

| Step | Result |
| --- | --- |
| 0 Prerequisites | Pass |
| 2 Install through the Docker fallback | Pass. Messages as expected |
| 3 `--version` and `--probe` | Pass |
| 4 Press, no drive mounted | Pass. Watcher spawned the handler, exit 0. The notification appeared; there was no syslog line for "nothing to copy" (added in 2026.12.21) |
| 5 Press with a vfat stick | Pass. Copy complete (the one file not copied was under `System Volume Information`, excluded on purpose), incremental second press, ownership `nobody:users`, a second press during a copy logged as ignored |
| 6 Destination safety checks | Pass. All three bad destinations rejected with red alert notifications, nothing created |
| 7a Service disabled, 7c all build methods unavailable, 7d garbage cached binary | Pass |
| 9 Settings page | Pass. Apply wrote the `.cfg` and restarted the watcher, twice |
| 12 Remove and reinstall | Pass. Settings kept, binary rebuilt. Note: `plugin remove` deletes the cached source and binary, so a reinstall needs a published release (or the source put back by hand) |
| 13a to 13e, 13g Script mode (2026.12.21, 2026-12-21) | Pass. Success run with the drive as argument and in `USB_MOUNTS`, "started" and "finished" notifications with exit code, duration and last output; second press during a run ignored; failing script (not executable, run through `bash`) gave a red alert with exit code 3; bad path and empty path gave red alerts; no drive gave the amber warning (Yes) or ran with no arguments (No); switching back to the built-in copy worked. The settings page with the new fields rendered and saved correctly. 13f (the real restic script) not done |
| 11 Soak | Running since 2026-12-18. Fan and temperature behaviour not recorded yet |

Not yet done: 7b (missing library, skipped because the QNAP-EC helper also uses that file and the fans could be affected), 8 (needs a release), 10 (array stop/start and reboot; the NAS is in use), NTFS or exFAT stick, two sticks at once, 13f (the real restic script).

Findings from this run, all fixed in 2026.12.21 unless stated: the built-in copy's parent folder was owned by `root`; "nothing to copy" was only a notification; the default destination `/mnt/user/backups` does not match a share called `Backups` (left as it is on purpose, set it in the settings); the `curl ... 404` line shows on every install until a release tag exists (accepted, goes away with releases).

Findings from the script-mode run: (1) installing 2026.12.21 before the tag `v2026.12.21` existed failed, because `SRC_URL` points at the tag and `plugin remove` had deleted the cached source; the fix is to publish the tag first (workaround used: download `src/usbbtn.c` from `main` into the flash drive's `src` folder by hand, then `rc.usbbtn build force`). (2) A stick pulled while still mounted leaves a stale mount of the old device, and Unassigned Devices then shows REBOOT when the stick returns under a new name (`sdf` to `sdg`). The plugin ignores the dead mount correctly. Clear it with `umount -l <mountpoint>`; users should unmount in Unassigned Devices before pulling the drive. (3) The built-in copy's chown of the destination folder only applies when the plugin creates it; a folder left over from an older version stays `root`.

## What has been written but never run (as of the start of the first test run)

| Item | Notes |
| --- | --- |
| Full watcher loop, handler spawn, edge detection, single-instance lock | Only the read call itself ran, not the loop around it |
| `--version` and `--probe` flags | Added after the proof of concept |
| `on-press.sh` | Never executed. The USB detection (`/sys/block/<disk>` contains `/usb`) and `lsblk -no PKNAME` logic need a real drive |
| `rc.usbbtn` fallback chain (download, gcc, Docker) | Never executed |
| The `.plg` as a whole, Unraid event hooks (`started`, `stopping_svcs`) and the settings page markup (`mk_option`, `/update.php`, `#file`, `#command`) | Never installed. The XML was checked with `xmllint` while drafting this repo and `src/usbbtn.c` compiled with `gcc`, both in a sandbox only |
| GitHub Actions workflow and the SHA-256 pinning flow | Never run |
| The `YOUR-GITHUB-USER` placeholders | Not yet replaced |

## Known risks and open questions

1. **Other QNAP models.** The EC path is verified on the TS-464 only. `--probe` proves the call returns, not that the bit means the same thing elsewhere. Needs community testing before any "supported models" claim. Keep the wording "tested on TS-464".
2. **Library provenance.** The QNAP-EC plugin may bundle a library taken from a TS-873A (QTS 4.5.4.1800). Find out which file the Unraid plugin actually ships and whether it ever changes. A library update could change function addresses (harmless, we resolve by name) or behaviour.
3. **Controller contention.** The button read takes the library's EC lock, but whether fan polling uses the same lock is unverified. A multi-day soak test with fan monitoring is required before wide release.
4. **Handler depends on Unassigned Devices.** If a drive is plugged in but not mounted, the copy reports "nothing to copy". Decide whether to mount unmounted USB drives from the plugin or to document the dependency.
5. **Handler details never exercised:** file ownership (`nobody:users`), exFAT and NTFS sticks, labels with spaces, two sticks at once, very large copies, drive removed mid-copy.
6. **Settings page** may need markup fixes. As a fallback the `.cfg` can be edited by hand and `rc.usbbtn restart` applied.
7. **Plugin name and the pinned `min="6.12.0"`.** Confirm the minimum Unraid version and check that the page, icon and event names behave on older releases.
8. **Hash step is manual.** The hash is pasted into the `.plg` after the release is built, so the tag's `.plg` never contains its own hash and users must install from `main`. Consider automating (the workflow committing the hash back).
9. **Legal and policy.** The plugin does not redistribute QNAP's library, but it depends on it. Check Community Applications submission rules and the library's licensing status before submitting.

## Next steps, in order

1. ~~Create the GitHub repo and replace the placeholder.~~ Done (`haris2887/usb-copy-button`).
2. Work through `TESTING.md` on the TS-464. Mostly done, see the results above. Still open: step 10 (reboot and array stop/start), the new script-mode tests (step 13), and other filesystems.
3. Run the soak test (step 11) while using the NAS normally.
4. Publish the first release (procedure below), paste the hash, and retest the download path on a machine without Docker and gcc.
5. Decide the unmounted-drive question (risk 4) and implement it or document it.
6. Write the user README properly, with screenshots, and set up a support thread on the Unraid forums.
7. Call for testers with other IT8528 QNAP models. Collect `--probe` output and whether the button reads correctly.
8. Prepare the Community Applications template and submit.

## Roadmap ideas (not started)

- Package as a `.txz` instead of inline files, with scripts as real files in the repo and a build step generating the `.plg`. This also makes `shellcheck` and unit testing easy.
- Optional modes: NAS to USB, a copy-on-plug-in mode that does not need the button at all, a long-press action.
- Front USB LED feedback while copying (panq has reverse-engineered LED code for some models; nothing here has been tried).
- Per-device destination and a list of devices to ignore.
- Make the hash step automatic in the release workflow.
- Investigate the `qnap8528` module as a cleaner long-term route (real input events), once its TS-464 support and coexistence with `qnap_ec` are known.

## Release procedure

1. Update `src/usbbtn.c` and the `.plg` (bump `version` in the entity list, add a `CHANGES` entry). The version format is `YYYY.MM.DD`; add a letter suffix for a second release in one day.
2. Commit and push to `main`.
3. Tag `v<version>` (for example `v2026.12.18`) and push the tag. The workflow builds the binary and creates the release.
4. Open the workflow run summary and copy the `binsha256`. Alternatively, download `usbbtn-x86_64.sha256` from the release.
5. Put the hash in the `binsha256` entity of the `.plg`, commit and push to `main`. Users install from `main`.
6. On a clean machine without Docker and without gcc, install the plugin from the raw URL and confirm the log says "Watcher ready (prebuilt download)".

`BIN_URL` and `SRC_URL` are built from the `repo` and `version` entities, so they follow the tag automatically.

## Instructions for the first Claude Code session

1. Read `CLAUDE.md`, then this file, then `docs/ARCHITECTURE.md`.
2. Run the static checks. Look for problems in the embedded scripts by reading them carefully, since they have never run (quoting, `set` behaviour, paths, `lsblk` and `findmnt` output on Unraid).
3. Ask the maintainer to run `docs/TESTING.md` on the TS-464 and paste results. Treat each failure as a bug to fix, then update `STATUS-AND-NEXT-STEPS.md` with what became verified.
4. Keep the safety rules from `CLAUDE.md`.
