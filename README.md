| Supported Targets | ESP32 |
| ----------------- | ----- |

# Ball Machine

Firmware for an ESP32-based ball machine with five independently-controlled
motors, driven over PWM and commandable from an Android phone over BLE.

For the full requirements, design decisions, implementation history,
unsuccessful approaches, validation record, and remaining work, see
[docs/PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md](docs/PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md).

A bare-bones installable control app is live at
[https://injoom.github.io/ball-machine/](https://injoom.github.io/ball-machine/)
and its source is in the repository-root web files; see
[docs/PWA_DESIGN_PLAN.md](docs/PWA_DESIGN_PLAN.md) for its design.
For plain-language operating and OTA instructions, see
[docs/USER_GUIDE.md](docs/USER_GUIDE.md).

## Hardware

| Motor | Driver | GPIO(s) | PWM group |
| --- | --- | --- | --- |
| Upper (launcher) | BTS7960 | GPIO32 | Launcher (200 Hz) |
| Lower (launcher) | BTS7960 | GPIO19 | Launcher (200 Hz) |
| Vertical angle | BTS7960 | GPIO26 (up), GPIO27 (down) | Vertical (200 Hz) |
| Feeder | XY-MOS | GPIO17 | Feed/Sweep (200 Hz) |
| Sweep | XY-MOS | GPIO16 | Feed/Sweep (200 Hz) |

All pin assignments, PWM frequencies, ramp timing, and vertical-angle
calibration constants live in one place: [main/pin_config.h](main/pin_config.h).

Notes:

* GPIO26/GPIO27 are mutually exclusive: the firmware never drives both at
  once, and ramps the active one down to 0% before switching direction.
* Every duty-cycle change (including stop) ramps smoothly over
  `PWM_RAMP_FULL_SCALE_MS` (2 seconds for a full-scale change) instead of
  stepping instantly.
* The vertical angle motor drives a traveling nut with no end-of-travel
  limit switch. Its angle (bounded to 20°-45°) is *estimated* from how long
  and how hard the motor has run, using a placeholder calibration constant
  (`VERTICAL_DEG_PER_SEC_AT_FULL_DUTY` in `pin_config.h`) that **must be
  measured on real hardware and updated** — until then the reported angle
  will drift from reality. The estimate is not persisted across reboot, so
  the vertical motor must be re-homed (`CMD_VERTICAL_HOME`) after every
  power cycle.

## Firmware architecture

```
├── CMakeLists.txt
├── pytest_ball_machine.py     Boots the firmware and checks the startup log
├── sdkconfig.defaults         Enables NimBLE, OTA partitions, size-optimized build
├── partitions.csv             Active 2MB-flash partition table (two ~960KB OTA slots)
├── partitions_4mb.csv         Alternate 4MB-flash partition table (two ~1.875MB OTA slots)
├── main
│   ├── CMakeLists.txt
│   ├── pin_config.h           GPIOs, PWM frequencies, ramp timing, vertical calibration
│   ├── pwm_channel.[ch]       Generic ramped LEDC-PWM channel registry + emergency stop
│   ├── launcher_mixer.[ch]    Speed/Spin/Gain to bounded Upper/Lower duty mixing
│   ├── motor_control.[ch]     Upper/Lower/Feeder/Sweep motor duty control
│   ├── vertical_motor.[ch]    Up/down interlock, angle estimation, homing, auto-seek
│   ├── presets.[ch]           NVS-backed "shot" presets (8 slots)
│   ├── ble_service.[ch]       NimBLE GATT command/status service for phone control
│   ├── ota_service.[ch]       Wi-Fi AP + HTTP server for wireless firmware updates
│   └── ball_machine.c         app_main: wires all modules together at boot
├── index.html                 Single-screen Web Bluetooth PWA layout
├── app.js                     PWA UI state, Speed/Spin controls, and heartbeat
├── ble.js                     Web Bluetooth transport + protocol encode/decode
├── styles.css                 Minimal responsive styling
├── manifest.json              Home-screen installation metadata
├── service-worker.js          Offline caching of the application shell
└── README.md                  This file
```

`app_main` leaves every motor off at boot; nothing moves until a command is
received over BLE.

## BLE control protocol

The firmware advertises as `BallMachine`. It does not advertise its custom
128-bit service UUID (it would not fit in the legacy 31-byte advertising
payload alongside the device name), so a phone app must connect and perform
GATT service discovery to find it.

There is no pairing, bonding, or encryption in this version — anyone within
BLE range who connects can issue commands. Treat this as suitable for
private/offline use only.

The custom service exposes two characteristics:

* **Command** (write-only): a single binary opcode + payload per write.
* **Status** (read + notify): a packed struct reporting current state,
  notified every 500 ms while a client is subscribed.

### Command opcodes

| Opcode | Name | Payload |
| --- | --- | --- |
| `0x01` | `CMD_SET_DUTY` | `motor_id:u8`, `duty_percent:u8` |
| `0x02` | `CMD_VERTICAL_JOG` | `direction:u8`, `duty_percent:u8` |
| `0x03` | `CMD_VERTICAL_SEEK_ANGLE` | `angle_deg:f32`, `duty_percent:u8` |
| `0x04` | `CMD_VERTICAL_HOME` | `angle_deg:f32` |
| `0x05` | `CMD_EMERGENCY_STOP` | (none) |
| `0x06` | `CMD_CLEAR_EMERGENCY_STOP` | (none) |
| `0x07` | `CMD_PRESET_SAVE` | `slot:u8` (0-7) |
| `0x08` | `CMD_PRESET_APPLY` | `slot:u8` (0-7) |
| `0x09` | `CMD_ENTER_OTA_MODE` | (none) — see [OTA firmware updates](#ota-firmware-updates) |
| `0x0A` | `CMD_SET_LAUNCHER_MIX` | `speed_percent:u8`, `spin_percent:i8`, `gain_percent:u8` |
| `0x0B` | `CMD_HEARTBEAT` | (none) |

`motor_id`: `0`=Upper, `1`=Lower, `2`=Feeder, `3`=Sweep.
`direction` (vertical jog): `0`=stop, `1`=up (GPIO26), `2`=down (GPIO27).

`CMD_EMERGENCY_STOP` immediately (non-ramped) zeroes every PWM output and
latches an emergency-stop state that blocks all motion until
`CMD_CLEAR_EMERGENCY_STOP` is sent. This is distinct from a BLE disconnect,
which instead ramps every motor down normally (respecting `RAMP_TIME_MS`)
and stops vertical jogging.

`CMD_SET_LAUNCHER_MIX` atomically updates both throwing wheels. Speed is
0-100%, Spin is -100% (backspin) to +100% (topspin), and Gain is 0-50%
(30% default). Nonzero launcher speeds use a 10% minimum wheel duty. The
firmware automatically reduces differential near the 10% and 100% boundaries
to preserve mean speed without clipping one wheel independently.

The PWA sends `CMD_HEARTBEAT` once per second. If no control command or
heartbeat arrives for three seconds while the launcher or feeder is requested,
the firmware ramps the throwing wheels and feeder to zero. A launcher
Speed/Spin/Gain change also pauses an active feeder for two seconds so the
wheels can spin up before another ball is fed.

### Status payload (packed, little-endian)

| Field | Type |
| --- | --- |
| `emergency_stopped` | `u8` |
| `vertical_homed` | `u8` |
| `vertical_angle_deg` | `f32` |
| `vertical_direction` | `u8` |
| `vertical_duty_percent` | `u8` |
| `duty_upper_percent` | `u8` |
| `duty_lower_percent` | `u8` |
| `duty_feeder_percent` | `u8` |
| `duty_sweep_percent` | `u8` |
| `launcher_speed_percent` | `u8` |
| `launcher_spin_percent` | `i8` |
| `launcher_gain_percent` | `u8` |
| `requested_feeder_duty_percent` | `u8` |
| `feeder_interlocked` | `u8` |
| `command_timed_out` | `u8` |

## OTA firmware updates

Firmware can be updated wirelessly instead of over USB, using
`main/ota_service.c`. Entering update mode is a one-way trip until the
device reboots — it does **not** run BLE and the update server at the same
time:

1. Send `CMD_ENTER_OTA_MODE` (opcode `0x09`) over BLE. The ESP32 immediately
   latches an emergency stop (all motors off and locked) and stops the BLE
   service.
2. It starts a Wi-Fi access point named **`BallMachine-Update`**
   (WPA2-PSK, password `ballmachine` — change `OTA_AP_PASSWORD` in
   `ota_service.c` for your deployment).
3. Connect your phone or computer to that access point and browse to
   `http://192.168.4.1/`. A bare-bones page lets you choose a
   `ball_machine.bin` file (from `build/ball_machine.bin` after `idf.py
   build`) and upload it.
4. On success, the device reboots into the new firmware. On failure, the
   page reports the error and the AP/server stay up so you can retry without
   power-cycling. Visiting `http://192.168.4.1/cancel` reboots back into the
   current firmware without flashing anything.
5. The new firmware is only treated as permanently valid once it reaches
   `ota_service_init()` in `app_main` on its next boot (i.e. NVS, all
   motors, and BLE initialized without crashing or hanging). Until then it
   is in a "pending verify" state; if it crashes or hangs before that point,
   the bootloader automatically rolls back to the previous firmware slot.

There is no authentication beyond the Wi-Fi password and no HTTPS/signature
checking on the uploaded image: treat this as suitable for private/offline
use only, same as the BLE command service.

### OTA flash size (important)

OTA requires two application partitions (so there's always a previous,
known-good copy to roll back to), defined in `partitions.csv`. This
firmware was originally configured for a **2MB** flash chip
(`CONFIG_ESPTOOLPY_FLASHSIZE_2MB`), which only leaves room for two ~960KB
OTA slots. Adding Wi-Fi + an HTTP server for OTA roughly doubled the
firmware's size from ~560KB to ~950KB even with size-optimized compilation
(`CONFIG_COMPILER_OPTIMIZATION_SIZE`, enabled in `sdkconfig.defaults`) —
**that leaves only about 3% free space in each OTA partition**, which is
too tight to safely add any more code later without the build failing.

If your board's actual flash chip is **4MB** (common on many ESP32-WROOM-32
modules even when a project defaults to 2MB), switch to the much roomier
layout in `partitions_4mb.csv` (two ~1.875MB OTA slots) instead:

1. Check your board's real flash size: run `esptool.py flash_id`, or look
   for "Detected flash size: ..." in the output of `idf.py -p PORT flash`.
2. In `sdkconfig.defaults`, change:
   ```
   CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions_4mb.csv"
   CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
   ```
   (`CONFIG_ESPTOOLPY_FLASHSIZE_2MB=y` is the current default and should be
   removed/replaced, not left alongside the 4MB line.)
3. Delete `sdkconfig` and run `idf.py reconfigure` to regenerate it, then
   `idf.py build`.

If your board genuinely only has 2MB of flash, OTA still works today, but
treat the 3% margin as a known fragility: any further firmware growth (more
BLE commands, bigger presets, bug fixes with extra code) is likely to
immediately overflow the OTA partition and fail to build, at which point
further size-reduction work (e.g. trimming unused Wi-Fi/BT features via
`idf.py menuconfig`) would be required.

## Building and flashing

```
. $IDF_PATH/export.sh
idf.py build
idf.py -p PORT flash monitor
```

`sdkconfig.defaults` enables the NimBLE Bluetooth stack
(`CONFIG_BT_ENABLED`, `CONFIG_BT_NIMBLE_ENABLED`); if you ever delete
`sdkconfig`, running `idf.py reconfigure` will regenerate it from the
defaults file.

## PWA control app

The repository-root web files provide a bare-bones, installable Progressive
Web App that controls
the throwing wheels through a Speed slider, Spin slider/presets, and
programmable Spin Strength. It shows the resulting Upper/Lower duties but
does not expose them as independent primary controls. Sweep and Feeder retain
their ±10%/Stop controls. The app also provides Emergency Stop / Clear
Emergency Stop; Vertical Angle controls remain non-functional placeholders
(see [docs/PWA_DESIGN_PLAN.md](docs/PWA_DESIGN_PLAN.md)).

It is plain HTML/CSS/JS with no build step or framework. It is hosted through
GitHub Pages at:

<https://injoom.github.io/ball-machine/>

Open that HTTPS address in Chrome on Android. A local
`python3 -m http.server` is useful for desktop layout testing, but it does
not provide the HTTPS origin required for phone-to-ESP32 Web Bluetooth.

Then use Chrome's "Add to Home screen" / "Install app" prompt to install it.
Connecting still requires pressing "Connect to BallMachine" and picking the
device from the browser's native Bluetooth device picker.

## Testing

`pytest_ball_machine.py` boots the firmware (on real ESP32 hardware, via
`pytest-embedded`) and checks for the expected startup log lines — that the
four simple motors and the vertical motor are configured, that BLE
advertising starts, and that the controller reaches its ready state. It does
not exercise BLE commands or motor behavior.

The PWA has no automated test suite (no BLE emulator is available); it was
manually verified against a mocked Bluetooth transport for layout, state
transitions, duty clamping, and emergency-stop behavior, but has not yet been
exercised against real ESP32 hardware over actual Bluetooth.

## Troubleshooting

* Program upload failure

    * Hardware connection is not correct: run `idf.py -p PORT monitor`, and reboot your board to see if there are any output logs.
    * The baud rate for downloading is too high: lower your baud rate in the `menuconfig` menu, and try again.

## Known limitations / follow-ups

* `VERTICAL_DEG_PER_SEC_AT_FULL_DUTY` in [main/pin_config.h](main/pin_config.h)
  is a placeholder and must be calibrated against the real hardware.
* No BLE pairing/bonding/encryption.
* Vertical angle is not persisted across reboot or power loss; re-home after
  every power cycle.
* The GitHub Pages control app has not been tested against real ESP32
  hardware over actual Bluetooth; any other BLE Central app (or a script
  using a library such as `bleak`) can also control the machine.
* OTA updates have no authentication beyond the Wi-Fi AP password and no
  image signing/HTTPS. The 2MB-flash partition layout also leaves very
  little headroom for firmware growth — see
  [OTA flash size](#ota-flash-size-important).
