# Ball Machine Project Requirements and Development Record

This document consolidates the project's objectives, hardware and software
requirements, architecture, design decisions, implementation history,
unsuccessful approaches, validation performed, and remaining work.

It describes the repository's current state. The README remains the concise
operator reference; this document is the longer engineering record.

## 1. Project objective

Build an ESP32-based controller for a five-motor ball machine that:

- independently controls the upper launcher, lower launcher, feeder, sweep,
  and vertical-angle motors;
- generates fixed-frequency PWM while allowing each motor's duty cycle to be
  changed independently;
- prevents unsafe vertical-motor direction combinations;
- exposes control and status through Bluetooth Low Energy (BLE) for use from
  an Android phone;
- supports reusable shot presets;
- can receive firmware updates over the air (OTA), without requiring routine
  USB access; and
- leaves room for a minimal Android-installable Progressive Web App (PWA).

Safety takes priority over convenience. All motors must remain off at boot,
normal changes must ramp rather than step abruptly, and an emergency stop must
immediately disable every PWM output.

## 2. Hardware requirements

| Motor | Driver | ESP32 output | Required behavior |
| --- | --- | --- | --- |
| Upper launcher | BTS7960 | GPIO32 | Fixed-frequency PWM, variable duty |
| Lower launcher | BTS7960 | GPIO19 | Fixed-frequency PWM, variable duty |
| Vertical angle, up | BTS7960 | GPIO26 | Fixed-frequency PWM, variable duty |
| Vertical angle, down | BTS7960 | GPIO27 | Fixed-frequency PWM, variable duty |
| Feeder | XY-MOS | GPIO17 | Fixed-frequency PWM, variable duty |
| Sweep | XY-MOS | GPIO16 | Fixed-frequency PWM, variable duty |

Current hardware configuration:

- All PWM groups run at 200 Hz.
- LEDC uses 10-bit duty resolution.
- A full-scale 0%-to-100% transition takes 2,000 ms, updated every 20 ms.
- Upper and lower launcher duty is capped at 100%.
- Nonzero Speed/Spin launcher commands use a 10% minimum wheel duty and
  automatically reduce differential near the 10%/100% boundaries.
- Feeder, sweep, and vertical commands accept 0%-100%.
- GPIO26 and GPIO27 are mutually exclusive. Direction changes first ramp the
  active side to zero before enabling the opposite side.

The authoritative definitions are in `main/pin_config.h` and
`main/motor_control.h`.

## 3. Vertical-angle requirements and limitations

The vertical motor moves a traveling nut on a screw without a limit switch or
position sensor. Therefore:

- Position is estimated by integrating commanded direction, duty, and elapsed
  time.
- The software angle range is 20-45 degrees.
- The current default home angle is 45 degrees.
- Automatic seeking stops within 0.5 degrees of the requested target.
- The calibration value is currently a placeholder:
  `VERTICAL_DEG_PER_SEC_AT_FULL_DUTY = 5.0`.
- The estimate is not persisted and is not trustworthy after power loss,
  manual movement, a stall, or accumulated mechanical error.
- The mechanism must be physically placed at a known angle and re-homed after
  every reboot before angle-based commands can be trusted.

Physical end stops, limit switches, or a position sensor remain strongly
recommended for the final machine. Software time integration cannot provide
the same protection.

## 4. Firmware requirements

### 4.1 PWM and motor control

- Use ESP-IDF's LEDC peripheral.
- Keep PWM frequency constant while changing duty.
- Share LEDC timers only among outputs that use the same frequency.
- Maintain independent target duty for each motor.
- Ramp all normal starts, stops, and duty changes.
- Immediately force all registered outputs to zero for emergency stop.
- Keep the emergency-stop state latched until explicitly cleared.
- Do not automatically resume prior motor targets when the latch is cleared.

### 4.2 Boot behavior

At startup, the firmware must:

1. initialize NVS;
2. configure the four single-direction motors;
3. configure the vertical motor;
4. start the shared PWM ramp task;
5. initialize presets;
6. initialize BLE and begin advertising;
7. confirm a pending OTA image only after the preceding initialization
   succeeds; and
8. report that the controller is ready.

No output may be driven above zero merely because the controller booted.

### 4.3 Presets

- Provide eight NVS-backed preset slots.
- Save upper, lower, feeder, and sweep duty targets.
- Include a vertical target only when the vertical axis is homed.
- Preserve presets across reboot.
- Do not preserve the current vertical position estimate across reboot.

## 5. BLE requirements and protocol

The ESP32 advertises as `BallMachine` and provides one custom service:

- Service UUID: `ba11ac41-1000-4000-8000-000000000001`
- Command characteristic: `ba11ac41-1000-4000-8000-000000000002`
- Status characteristic: `ba11ac41-1000-4000-8000-000000000003`

The service UUID is discovered after connecting; it is not included in the
legacy advertising payload because the full name and UUID do not fit together.

### 5.1 Commands

All multibyte values are little-endian.

| Opcode | Command | Payload |
| --- | --- | --- |
| `0x01` | Set motor duty | `motor_id:u8`, `duty_percent:u8` |
| `0x02` | Vertical jog | `direction:u8`, `duty_percent:u8` |
| `0x03` | Vertical seek | `angle_deg:f32`, `duty_percent:u8` |
| `0x04` | Set vertical home | `angle_deg:f32` |
| `0x05` | Emergency stop | None |
| `0x06` | Clear emergency stop | None |
| `0x07` | Save preset | `slot:u8` (0-7) |
| `0x08` | Apply preset | `slot:u8` (0-7) |
| `0x09` | Enter OTA mode | None |
| `0x0A` | Set launcher mix | `speed_percent:u8`, `spin_percent:i8`, `gain_percent:u8` |
| `0x0B` | Control heartbeat | None |

Motor IDs:

- `0`: Upper
- `1`: Lower
- `2`: Feeder
- `3`: Sweep

Vertical directions:

- `0`: Stop
- `1`: Up / increase estimated angle / GPIO26
- `2`: Down / decrease estimated angle / GPIO27

### 5.2 Status

The packed status characteristic is readable and notifies subscribed clients
every 500 ms. Its fields are:

1. `emergency_stopped:u8`
2. `vertical_homed:u8`
3. `vertical_angle_deg:f32`
4. `vertical_direction:u8`
5. `vertical_duty_percent:u8`
6. `duty_upper_percent:u8`
7. `duty_lower_percent:u8`
8. `duty_feeder_percent:u8`
9. `duty_sweep_percent:u8`
10. `launcher_speed_percent:u8`
11. `launcher_spin_percent:i8`
12. `launcher_gain_percent:u8`
13. `requested_feeder_duty_percent:u8`
14. `feeder_interlocked:u8`
15. `command_timed_out:u8`

The PWA sends a heartbeat once per second. If neither a heartbeat nor a
control command arrives for three seconds while launcher/feeder motion is
requested, firmware stops both throwing wheels and the Feeder. A launcher
mix change pauses an active Feeder for two seconds before restoring its
requested duty.

### 5.3 Current BLE security limitation

BLE currently has no pairing, bonding, authentication, or encryption. Anyone
within range who discovers and connects to the service can issue commands.
This is acceptable only for private development and testing. Production use
requires BLE security and a review of command authorization and fail-safe
behavior.

## 6. Android control direction

Several control approaches were considered:

- **nRF Connect:** recommended for development and protocol testing because it
  can write raw opcode payloads and subscribe to status notifications without
  creating a custom app.
- **Python with Bleak:** useful as a lightweight cross-platform engineering
  tool, but not the intended Android end product.
- **Native Android application:** offers the most control and polish but has
  substantially higher development and maintenance cost.
- **Installable PWA using Web Bluetooth:** selected as the preferred first
  Android-facing product because Chrome on Android can install it, it can use
  the existing GATT protocol, and it avoids Android Studio and Play Store
  deployment.

Web Bluetooth limitations must be accepted: Chrome-compatible browsers are
required, iOS support is unsuitable, and background BLE behavior is limited.

### 6.1 Bare-bones PWA

The PWA is implemented in the repository-root web files
([index.html](../index.html), [app.js](../app.js), and [ble.js](../ble.js)).
The full design plan is in [PWA_DESIGN_PLAN.md](PWA_DESIGN_PLAN.md). It is
deployed through GitHub Pages at
<https://injoom.github.io/ball-machine/>.

The single-screen controls are:

| Area | Controls |
| --- | --- |
| Throwing wheels | Speed 0%-100%, Spin -100% to +100%, Spin Strength 0%-50%, presets, Stop |
| Sweep | Increase 10%, decrease 10%, stop |
| Feeder | Increase 10%, decrease 10%, stop |
| Vertical | Up 10%, down 10% placeholders only |

Implemented PWA requirements:

- Minimal menus and visual design (plain HTML/CSS/JS, no framework).
- A clear connect/disconnect/connecting/lost-connection state.
- Sends atomic `CMD_SET_LAUNCHER_MIX` writes after a 75 ms slider debounce and
  displays firmware-reported Upper/Lower duties.
- Sends a one-second heartbeat and displays feeder-interlock/control-timeout
  states.
- Retains `CMD_SET_DUTY` for Feeder and Sweep.
- Vertical buttons are visibly labeled `PLACEHOLDER`, remain disabled via the
  `disabled` attribute, and are never wired to any BLE call.
- An emergency-stop button (`CMD_EMERGENCY_STOP`) and a separate, deliberate
  clear-stop button (`CMD_CLEAR_EMERGENCY_STOP`).
- Disables motion controls when disconnected or emergency-stopped.
- Surfaces unexpected disconnection and command errors rather than pretending
  an operation succeeded (failed commands do not optimistically update the
  displayed duty or emergency-stop state).
- Status notifications are treated as authoritative and correct any
  optimistic UI updates.
- Includes a manifest and offline-caching service worker for installability.

Implemented but not yet validated on real hardware (no ESP32/Android device
available in this development environment): stage 9 of the design plan,
end-to-end testing against the ESP32 over actual BLE in Chrome on Android.
Verified instead via a static-file server and browser automation using a
mocked `BallMachineBLE` transport, which confirmed extended status rendering,
debounced launcher writes, spin presets, connect/disconnect states, and
feeder-interlock visibility.

## 7. OTA requirements and implemented workflow

OTA was added to avoid requiring physical USB access for each firmware update.
The selected design uses a temporary Wi-Fi access point and browser upload
page, triggered over BLE.

Workflow:

1. A BLE client writes opcode `0x09`.
2. A deferred FreeRTOS task waits briefly so the ATT write response can be
   transmitted.
3. The controller immediately latches emergency stop and stops BLE activity.
4. The ESP32 starts WPA2 access point `BallMachine-Update`, channel 1, with a
   maximum of one client.
5. The user connects using the current development password `ballmachine`.
6. The user opens `http://192.168.4.1/`.
7. The embedded page sends the selected `ball_machine.bin` as the raw body of
   `POST /update`.
8. The server streams the request to the inactive OTA partition in 1,024-byte
   chunks.
9. ESP-IDF validates the image, selects the new boot partition, and reboots.
10. The new image is marked valid only after normal subsystem initialization.
    Otherwise the bootloader can roll back to the previous slot.

`GET /cancel` reboots without changing firmware. A failed upload leaves the
update server available for another attempt.

Entering OTA mode is deliberately a one-way transition for the current boot.
Normal BLE operation resumes only after reboot.

### 7.1 OTA security limitations

- The AP password is hardcoded and must be changed for deployment.
- The update page uses HTTP, not HTTPS.
- There is no application-level user authentication.
- Secure boot and signed firmware verification are not configured.
- ESP-IDF image validation catches corrupt/non-firmware data but does not by
  itself establish that an image came from a trusted developer.

## 8. Flash layout and capacity constraint

### 8.1 Active 2 MB layout

`partitions.csv` provides:

- NVS: `0x6000`
- OTA metadata: `0x2000`
- PHY initialization: `0x1000`
- OTA slot 0: `0xF0000` (960 KiB)
- OTA slot 1: `0xF0000` (960 KiB)

Application partitions are aligned to 64 KiB boundaries by ESP-IDF. The
generated layout places the two application slots at `0x20000` and
`0x110000`, ending at `0x1F0000`.

The size-optimized application is currently `0xE7AB0` bytes, leaving only
`0x8550` bytes (about 3%) in the smallest application partition. This is a
working configuration, but it is not a sustainable margin for continued
feature development.

### 8.2 Prepared 4 MB alternative

`partitions_4mb.csv` provides two `0x1E0000` slots, approximately 1.875 MiB
each. It has been validated by the ESP-IDF partition generator but is not the
active configuration because the physical board's actual flash capacity has
not been confirmed.

Before switching:

1. Run `esptool.py flash_id`, or inspect the "Detected flash size" line from
   `idf.py -p PORT flash`.
2. Confirm the hardware contains at least 4 MB.
3. Change the custom partition filename to `partitions_4mb.csv`.
4. replace the 2 MB flash-size setting with
   `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`;
5. regenerate `sdkconfig`; and
6. rebuild and reflash the complete partition table and application.

## 9. Development record

### 9.1 Project relocation and build/test repair

- The program was moved and renamed into the current `ball-machine` project.
- ESP-IDF CMake configuration and the pytest entry point were aligned with the
  new project name and startup behavior.
- The hardware pytest now checks the expected startup sequence and minimum
  free heap through `pytest-embedded`.
- The apparent editor errors on ESP-IDF headers such as
  `freertos/FreeRTOS.h`, `freertos/task.h`, `driver/ledc.h`, and `esp_err.h`
  were treated as toolchain/include-path configuration issues. These headers
  are supplied by ESP-IDF and compile correctly when the ESP-IDF environment
  and generated build configuration are active.

### 9.2 PWM foundation

- Added a reusable LEDC PWM-channel layer rather than implementing each motor
  separately.
- Added fixed-frequency, percentage-based duty control.
- Added one shared task that ramps every registered PWM channel.
- Added global emergency-stop behavior covering every registered channel.
- Centralized GPIOs, frequencies, resolution, timing, and vertical calibration
  in `main/pin_config.h`.
- Corrected duty handling so public APIs use a normalized 0%-100% value and
  conversion to the 10-bit LEDC count happens at the hardware boundary. This
  avoids interpreting percentage values as raw LEDC counts, one source of the
  earlier approximately 9% duty behavior.
- Reduced full-scale ramp time from 3,000 ms to 2,000 ms for better response.
- Initially added a 70% maximum for the upper and lower launcher motors, then
  raised it to 100% when full-range operation was requested.

### 9.3 Five-motor controller

- Implemented independent upper, lower, feeder, and sweep targets.
- Implemented vertical up/down interlocking.
- Added vertical jogging, manual homing, angle estimation, and automatic seek.
- Added normal ramped stop and immediate latched emergency stop.
- Ensured startup never restores movement automatically.

### 9.4 BLE and presets

- Added a NimBLE GATT service for binary commands and status.
- Added disconnect handling that normally ramps motors down.
- Added periodic status notifications.
- Added eight NVS-backed shot presets.
- Documented nRF Connect UUIDs, payloads, and little-endian encoding for
  development use.

### 9.5 Android/PWA planning and implementation

- Compared a native Android app, nRF Connect, Bleak tooling, BLE terminal
  approaches, and Web Bluetooth.
- Selected a PWA as the lowest-development-cost route to an installable
  Android-facing product.
- Defined the minimal per-motor controls and explicit nonfunctional vertical
  placeholders.
- Implemented the design in the repository-root web files: static
  single-screen layout, a `ble.js` Web Bluetooth transport module matching
  the GATT protocol
  exactly (service/characteristic UUIDs, opcode encoding, packed status
  decoding), `app.js` UI state handling (connect/connecting/connected/lost,
  10% stepping with per-motor clamping, emergency-stop/clear-stop, error
  surfacing), and a manifest + service worker for installability/offline app
  shell caching.
- Validated the implementation with a static file server and browser
  automation against a mocked transport (no physical ESP32/Android device
  available in this environment), confirming layout, state transitions, the
  100% launcher clamp, and emergency-stop behavior.
- Replaced the raw Upper/Lower primary controls with firmware-mixed Speed,
  Spin, and programmable Gain controls. Added atomic opcode `0x0A`, extended
  status, 75 ms PWA write throttling, spin presets, actual wheel-duty
  readouts, a two-second feeder spin-up interlock, and a one-second
  heartbeat/three-second firmware timeout.

### 9.6 OTA implementation

- Added a dual-slot custom partition table and bootloader rollback support.
- Added the Wi-Fi AP and embedded HTTP upload/cancel page.
- Added streamed raw-body OTA writes with explicit HTTP error responses.
- Added image finalization, boot-partition selection, delayed reboot, and
  first-boot validation.
- Added BLE opcode `0x09`.
- Added `ble_service_stop()` and shutdown guards so GAP callbacks do not
  restart advertising during the transition.
- Triggered OTA from a separate delayed task rather than tearing down BLE from
  inside its GATT callback.
- Deliberately left the idle NimBLE host initialized instead of attempting a
  riskier full host deinitialization; ESP32 software Wi-Fi/Bluetooth
  coexistence supports the short-lived update mode.
- Emergency-stopped all motors before enabling Wi-Fi or accepting an image.

## 10. Unsuccessful or rejected OTA approaches

These outcomes are retained because they explain the current configuration.

### 10.1 Initial debug build did not fit

With Wi-Fi and the HTTP server linked, the debug-oriented build grew to about
`0xFAE60` bytes, exceeding each 960 KiB OTA slot by roughly 44 KiB. The build
failed its application-size check.

Resolution: change from debug optimization (`-Og`) to size optimization
(`-Os`, `CONFIG_COMPILER_OPTIMIZATION_SIZE`). The resulting image fits, but
only with approximately 3% free space.

### 10.2 Excluding unused ESP-IDF components did not help

The linker map was checked for MQTT, HTTPS OTA/server, OpenThread,
Wi-Fi provisioning, local control, and protocomm archives. No objects from
those unused components were pulled into the final image. Link-time section
garbage collection was already doing the expected work, so adding component
exclusion rules would not materially reduce the image.

### 10.3 Wi-Fi is the dominant unavoidable cost

Archive-size inspection showed that the Wi-Fi networking, radio, WPA, TCP/IP,
and cryptography libraries account for much of the increase. Large
contributors included `net80211`, `mbedcrypto`, `lwip`, `pp`,
`wpa_supplicant`, and `phy`, in addition to the existing Bluetooth stack.

### 10.4 Open update access point rejected

Removing WPA2 could reduce some cryptographic overhead, but an open firmware
update network is an unacceptable security regression for a machine that
controls motors. The WPA2 AP was retained despite the flash cost.

### 10.5 BLE-chunked and cloud OTA not selected

- BLE-chunked OTA would require a custom transfer protocol, chunk ordering,
  retry/progress behavior, and client implementation.
- Cloud-hosted HTTPS OTA would require network credential provisioning,
  internet access, certificate handling, and a release-hosting workflow.

The local AP plus browser-upload approach was selected as the smallest usable
first implementation.

## 11. Validation completed

- ESP-IDF 5.3 build completes successfully for classic ESP32.
- Current binary size: `0xE7AB0`.
- Current smallest OTA partition: `0xF0000`.
- Current remaining space: `0x8550` (3%).
- The 2 MB and 4 MB partition tables pass the ESP-IDF partition generator.
- Editor diagnostics reported no errors in the OTA, BLE, boot, CMake,
  partition, or default configuration files.
- `pytest_ball_machine.py` parses successfully.
- The existing hardware pytest verifies startup logs and heap reporting.

Validation not yet completed:

- Real-device end-to-end BLE command testing.
- Real-device OTA upload, reboot, validation, and rollback testing.
- Verification of the physical board's flash capacity.
- Motor behavior under mechanical load.
- Vertical travel-rate calibration.
- End-stop and fault behavior on the final mechanism.

## 12. Current repository architecture

| Path | Responsibility |
| --- | --- |
| `main/pin_config.h` | Pins, PWM frequencies/resolution, ramp timing, vertical calibration |
| `main/pwm_channel.[ch]` | Generic LEDC registration, ramping, and emergency stop |
| `main/launcher_mixer.[ch]` | Pure bounded Speed/Spin/Gain mixer for Upper/Lower duties |
| `main/motor_control.[ch]` | Upper, lower, feeder, and sweep control |
| `main/vertical_motor.[ch]` | Direction interlock, jog, homing, estimate, and seek |
| `main/presets.[ch]` | Eight NVS-backed shot presets |
| `main/ble_service.[ch]` | NimBLE service, commands, status, and OTA trigger |
| `main/ota_service.[ch]` | Wi-Fi AP, HTTP upload server, OTA write, and validation |
| `main/ball_machine.c` | Initialization order and application entry point |
| `pytest_ball_machine.py` | Hardware startup smoke test |
| `sdkconfig.defaults` | NimBLE, OTA rollback, custom partitioning, and size optimization |
| `partitions.csv` | Active 2 MB dual-OTA layout |
| `partitions_4mb.csv` | Prepared 4 MB dual-OTA alternative |
| `index.html`, `app.js`, `ble.js`, `styles.css` | GitHub Pages PWA and Web Bluetooth control UI |

## 13. Remaining priorities

1. Identify the physical ESP32 flash size.
2. If it is 4 MB or larger, activate the 4 MB partition layout and rebuild.
3. Change the OTA AP password before deployment.
4. Calibrate the real vertical mechanism and update
   `VERTICAL_DEG_PER_SEC_AT_FULL_DUTY`.
5. Add physical travel protection or position feedback for the vertical axis.
6. Test BLE control, disconnect behavior, emergency stop, and all motor ramps
   on real hardware.
7. Test successful OTA, interrupted upload, invalid image, failed first boot,
   and rollback on real hardware.
8. Add BLE authentication and signed firmware/secure boot before use in an
   untrusted environment.
9. Test the deployed PWA at <https://injoom.github.io/ball-machine/>
   end-to-end against the real ESP32 using Chrome on Android (design plan
   stage 9; not yet possible in this development environment).
10. Expand hardware tests beyond startup logs to cover protocol parsing and
    safety invariants where practical.

## 14. Build and test commands

```sh
. "$IDF_PATH/export.sh"
idf.py build
idf.py -p PORT flash monitor
```

Hardware pytest:

```sh
pytest --embedded-services esp,idf pytest_ball_machine.py
```

Flash identification:

```sh
esptool.py flash_id
```

The exact serial-port argument may be required depending on the host setup.
