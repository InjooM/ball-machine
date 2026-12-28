| Supported Targets | ESP32 |
| ----------------- | ----- |

# Ball Machine

Firmware for an ESP32-based ball machine with five independently-controlled
motors, driven over PWM and commandable from an Android phone over BLE.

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
  `RAMP_TIME_MS` (3 seconds by default) instead of stepping instantly.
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
├── sdkconfig.defaults         Enables NimBLE (CONFIG_BT_ENABLED / CONFIG_BT_NIMBLE_ENABLED)
├── main
│   ├── CMakeLists.txt
│   ├── pin_config.h           GPIOs, PWM frequencies, ramp timing, vertical calibration
│   ├── pwm_channel.[ch]       Generic ramped LEDC-PWM channel registry + emergency stop
│   ├── motor_control.[ch]     Upper/Lower/Feeder/Sweep motor duty control
│   ├── vertical_motor.[ch]    Up/down interlock, angle estimation, homing, auto-seek
│   ├── presets.[ch]           NVS-backed "shot" presets (8 slots)
│   ├── ble_service.[ch]       NimBLE GATT command/status service for phone control
│   └── ball_machine.c         app_main: wires all modules together at boot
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

`motor_id`: `0`=Upper, `1`=Lower, `2`=Feeder, `3`=Sweep.
`direction` (vertical jog): `0`=stop, `1`=up (GPIO26), `2`=down (GPIO27).

`CMD_EMERGENCY_STOP` immediately (non-ramped) zeroes every PWM output and
latches an emergency-stop state that blocks all motion until
`CMD_CLEAR_EMERGENCY_STOP` is sent. This is distinct from a BLE disconnect,
which instead ramps every motor down normally (respecting `RAMP_TIME_MS`)
and stops vertical jogging.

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

## Testing

`pytest_ball_machine.py` boots the firmware (on real ESP32 hardware, via
`pytest-embedded`) and checks for the expected startup log lines — that the
four simple motors and the vertical motor are configured, that BLE
advertising starts, and that the controller reaches its ready state. It does
not exercise BLE commands or motor behavior.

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
* No Android app is included yet; any BLE Central app (or a script using a
  library such as `bleak`) that speaks the protocol above can control the
  machine.
