# Hardware findings

How we established that the front USB copy button can be read on a QNAP TS-464 running Unraid, and exactly what the evidence was. Everything here comes from commands run on the real NAS unless marked as an inference.

## Test system

- QNAP TS-464 (Intel Celeron N5095, Jasper Lake), running Unraid, kernel `6.12.90-Unraid`.
- QNAP-EC plugin installed (kernel module `qnap_ec`, version 1.1.2, author Stonyx, packaged for Unraid by ich777). It is what makes fan control work on this unit.
- Unraid's Dynamix Auto Fan was running and driving `/sys/devices/platform/qnap-ec/hwmon/hwmon4/pwm1` while we tested.
- The unit has a 3.69 GiB eMMC (QNAP's own boot flash) that Unraid ignores, and boots Unraid from a USB stick.

## Step 1: Is the button visible to Linux? No.

With the button pressed repeatedly:

- `udevadm monitor --kernel --udev` printed nothing.
- `/proc/bus/input/devices` listed only: PC Speaker, Sleep Button, Power Button (two ACPI entries) and Video Bus. Nothing resembling a USB copy button.
- `/dev/input/` had only `event0` to `event4` and `mice`, all belonging to the devices above.
- The kernel log (`dmesg`) had no line about a QNAP controller or a button.
- The interrupt-counter test was run incorrectly (before and after snapshots were taken back to back with no button press in between), so it proves nothing. It was not repeated, because a polled EC button would not raise its own interrupt anyway.

Conclusion: nothing in stock Linux or the existing driver reports this button. It has to be polled from the embedded controller.

## Step 2: What does the existing driver expose?

`ls -R /sys/devices/platform/qnap-ec/` showed only hwmon attributes: `fan1_input`, `fan22_input`, `fan32_input`, `fan7_input`, `fan8_input`, `pwm1`, `pwm21`, `pwm31`, `pwm7`, `temp1_input`, `temp6_input`. No button attribute.

`modinfo qnap_ec` showed module parameters `val_pwm_channels`, `sim_pwm_enable` and `check_for_chip`. Nothing button related.

How the driver works (from the project README and from inspecting the helper):

- Three parts: the kernel module `qnap-ec.ko`, a helper program `/usr/bin/qnap-ec` (20 KB), and QNAP's `libuLinux_hal.so`.
- The kernel module calls the helper on demand (it is not a resident process; `ps` showed none). The helper opens `/dev/qnap-ec` (`crw------- root root 10,261`) and talks to the kernel module with `ioctl`.
- The helper loads the QNAP library with `dlopen` and looks up functions with `dlsym`. Its imports are only `dlopen`, `dlsym`, `dlclose`, `dlerror`, `ioctl`, `open`, `close`, `openlog`, `syslog`, `strcmp`, `strncpy`. It contains no function-name strings for fans or buttons, so the function names and arguments are supplied by the kernel module over the ioctl. The helper is therefore a generic proxy and teaches nothing about how to call individual library functions.
- The helper is built with `-export-dynamic` (seen in a build log on the TrueNAS forum) and exports `Ini_Conf_Get_Field` and `Ini_Conf_Get_Field_Int`. Those exist so that the library, which expects its host program to provide them, can resolve them.
- The helper's `Ini_Conf_Get_Field` compares its first three string arguments to three hardcoded strings. If all match, it copies a hardcoded value into the output buffer and returns 0. For any other query it logs an error through `syslog` and returns -1. This is consistent with the reverse-engineering notes by guedou, which say the library reads `enc_sys_id` from the `Enclosure_0` section of `/etc/hal.conf` (value 8 means EC). We did not dump the strings to confirm. `/etc/hal.conf` does not exist on Unraid, which is why the helper supplies the answer itself.

## Step 3: The QNAP library

Location on the test system: `/usr/lib/libuLinux_hal.so` (installed by the QNAP-EC plugin). `ldd` shows it needs only `librt`, `libdl` and `libc`.

A string search (`grep -a -o -i '[A-Za-z_]*button[A-Za-z_]*'`) found button functions, and `nm -D` run inside a throwaway Debian container confirmed the library is **not stripped**. Exported button related symbols (addresses are specific to the library build on the test system):

| Symbol | Address |
| --- | --- |
| `GPIO_Does_Copy_Button_Press` | `7e9cf` |
| `GPIO_Does_Eject_Button_Press` | `7e948` |
| `GPIO_Does_Reset_Button_Press` | `7ea56` |
| `HAL_MB_Get_Button_Count` | `8ab87` |
| `HAL_MB_Get_Button_Name` | `8abb9` |
| `HM_Get_Oled_Button_Status` | `82694` |
| `HM_Get_Power_Button_Status` | `7f7df` |
| `HM_Set_Power_Button_Mode` (a setter, never call) | `7f743` |
| `cpld_sys_get_power_button_4_sec` | `190bff` |
| `ec_sys_get_oled_button_status` | `182e78` |
| `ec_sys_get_reset_button` | `178ca7` |
| `ec_sys_get_usb_button` | `178d6e` |
| `emcu_sys_get_power_button_2_sec` | `16181f` |
| `se_sys_get_button_count` | `11e5d9` |
| `se_sys_get_button_name` | `11e546` |
| `se_sys_get_ejt_button` | `103566` |
| `se_sys_get_oled_button_status` | `1034b3` |
| `se_sys_get_reset_button` | `1037aa` |
| `se_sys_get_usb_button` | `1035d7` |
| `sio_sys_get_reset_button` | `12e28b` |
| `sio_sys_get_usb_button` | `12e069` |
| `soc_sys_get_reset_button` | `16b6c2` |
| `soc_sys_get_usb_button` | `16b53e` |

Prefix meaning (inference from names and from the dispatcher): `ec_` is the embedded controller, `sio_` Super I/O, `soc_` SoC GPIO, `se_` a dispatcher that picks one of those per platform.

The library imports 18 `Ini_Conf_*` symbols (`Ini_Conf_Bitmap_Enumerate`, `Ini_Conf_Bitmap_Get_Next_Free_Bit`, `Ini_Conf_Bitmap_Get_Set_Count`, `Ini_Conf_Bitmap_Is_Bit_Set`, `Ini_Conf_Bitmap_Reset_Bit`, `Ini_Conf_Bitmap_Set_Bit`, `Ini_Conf_Get_Field`, `Ini_Conf_Get_Field_Int`, `Ini_Conf_Get_Field_uint64`, `Ini_Conf_Read_Lock_File`, `Ini_Conf_Remove_Field`, `Ini_Conf_Remove_LCK_File`, `Ini_Conf_Remove_Section`, `Ini_Conf_Set_Field`, `Ini_Conf_Set_Field_Int`, `Ini_Conf_Set_Field_uint64`, `Ini_Conf_Unlock_File`, `Ini_Conf_Write_Lock_File`) plus `ioperm` and `iopl` from libc. `src/usbbtn.c` provides all 18 as stubs that return -1.

## Step 4: Disassembly of the two functions that matter

Run with `objdump -d --no-show-raw-insn --disassemble=<name>` in a Debian container, reading the library read-only.

### `ec_sys_get_usb_button(int *out)`

- Takes one argument: a pointer to an `int`.
- Takes a lock keyed `0x4543` (ASCII "EC") through an internal function. A negative result means failure: it logs through `ERR_TRACE` and returns -1.
- Reads one byte from the EC: page `0x01`, register `0x43` (the code builds `0x143` and splits it into a page and register).
- Writes `*out = (byte & 0x04) != 0`, so 1 means pressed.
- Releases the lock and returns the status of the read (0 on success).

### `se_sys_get_usb_button(const char *, int *)`

- Compares its first argument to a string with `strcmp`, then reads an enclosure id through `Ini_Conf_Get_Field`, caches it in a global, and dispatches: id 1 to `sio_sys_get_usb_button`, 2 to `soc_sys_get_usb_button`, 5 to another internal function, 8 to `ec_sys_get_usb_button`.
- We deliberately bypass this dispatcher and call the EC function directly.
- The reason to expect the EC path on the TS-464 is that fan control through the EC works on this unit. That is an inference, and the hardware test below confirmed it for the TS-464 only.

## Step 5: Proof of concept result

A 30-second polling program (the first version of what is now `src/usbbtn.c`), built in a `debian:stable-slim` container and run **on the host** as root, printed on state change:

```
Polling for 30 seconds. Press and release the USB copy button.
[  0.00s] USB copy button state: 0
[ 18.84s] USB copy button state: 1
[ 19.35s] USB copy button state: 0
[ 20.10s] USB copy button state: 1
[ 20.60s] USB copy button state: 0
[ 21.36s] USB copy button state: 1
[ 21.61s] USB copy button state: 0
[ 22.36s] USB copy button state: 1
[ 22.86s] USB copy button state: 0
[ 25.63s] USB copy button state: 1
[ 26.13s] USB copy button state: 0
[ 26.89s] USB copy button state: 1
[ 27.39s] USB copy button state: 0
```

So 1 means pressed, 0 released, and a tap of about 0.25 s was caught at a 250 ms polling interval. The binary built on Debian stable (glibc 2.41 at that time) ran on the Unraid host without a missing-library or glibc-version error, which shows glibc compatibility is not a practical problem. `ldd` on it showed only `libc.so.6` and the loader.

## Known unknowns and risks

- **Which library build is in use.** The Stonyx repository README says the `libuLinux_hal.so` it bundles was taken from a QNAP TS-873A running QTS 4.5.4.1800, and advises replacing it with the library from the exact model. The QNAP-EC Unraid plugin may bundle that same file. It worked for the TS-464 button, but behaviour on other models depends on whichever library the plugin installs. We have not checked which one the test system has.
- **Other models.** Only the TS-464 is verified. Other IT8528-based models may use another register or bit, or a different path (`sio_`, `soc_`), and some QNAP units have no EC at all. The `--probe` self-test only proves that the call returns successfully. It cannot prove the bit means "USB copy button" on another model.
- **Coexistence with fan control.** `ec_sys_get_usb_button` takes and releases the library's own EC lock around its read, which is encouraging. We did not verify that the fan path (helper, then library) uses the same lock. During the 30-second test the Auto Fan script kept running and nothing misbehaved, but that is not a long-duration test. Watch the fans over several days.
- **Other front-panel functions.** The reset button, the USB LED and the other getters were not investigated. `panq` (guedou and Stonyx) has reverse-engineered code for the front USB LED on some models.

## References

- Stonyx QNAP-EC driver: https://github.com/Stonyx/QNAP-EC (files `qnap-ec-helper.c`, `qnap-ec-ioctl.h`, `libuLinux_hal-simulated.c`; the simulated library should show the function signatures the driver uses; we could not fetch these because GitHub rate-limited us, so they are unread)
- Unraid plugin for that driver: https://github.com/ich777/unraid-qnapec
- Stonyx PanQ: https://github.com/Stonyx/PanQ
- guedou's TS-453Be reverse-engineering notes, including how `se_lookup_sys_id` reads `/etc/hal.conf` and how EC functions are called after `iopl(3)`: https://github.com/guedou/TS-453Be/blob/master/doc/reversing.md
- Alternative kernel module `qnap8528` (0xGiddi): https://github.com/0xgiddi/qnap8528. Its feature list claims copy, reset and chassis button inputs through the kernel input subsystem. TS-464 support was not verified and it was not tried (see `DECISIONS.md`).
