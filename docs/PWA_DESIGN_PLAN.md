# Bare-Bones PWA Design Plan

This is the design plan for the installable Progressive Web App (PWA) that
provides a minimal, Android-installable Web Bluetooth control surface for the
ball machine, as an alternative to a native Android application or test tools
like nRF Connect. See
[PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md](PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md)
for why this approach was selected.

The implementation lives in the repository root:
[`index.html`](../index.html), [`app.js`](../app.js), [`ble.js`](../ble.js),
and [`styles.css`](../styles.css).
The deployed PWA is available at
<https://injoom.github.io/ball-machine/>.

## 1. Single-screen interface

No navigation menus, settings pages, or accounts.

```text
BALL MACHINE

[ Connect to BallMachine ]
Status: Disconnected

Speed                       50%
[ 0% ─────────●──────── 100% ]

Spin                  Flat (0%)
[ Backspin ───●──────── Topspin ]
[ Slice ] [ Flat ] [ Topspin ] [ Heavy ]

Spin strength                30%
[ 0% ─────────●───────── 50% ]

Upper wheel: 50%    Lower wheel: 50%
[ STOP THROWING WHEELS ]

Sweep Motor                 0%
[ -10% ] [ STOP ] [ +10% ]

Feeder Motor                0%
[ -10% ] [ STOP ] [ +10% ]

Vertical Angle Motor
[ ↑ 10% — PLACEHOLDER ]
[ ↓ 10% — PLACEHOLDER ]
These controls are not implemented.

[ EMERGENCY STOP ]
```

The page should use large, touch-friendly buttons and high-contrast text,
without animations or decorative elements.

## 2. Throwing-wheel behavior

| Control | Minimum | Maximum | Step/default |
|---|---:|---:|---:|
| Speed | 0% | 100% | 1% |
| Spin | -100% | +100% | 5% |
| Spin strength (gain) | 0% | 50% | 30% default |

The firmware, not the PWA, is authoritative for mixing Speed and Spin:

```text
upper = speed × (1 - gain × spin)
lower = speed × (1 + gain × spin)
```

Spin uses -1.0 to +1.0 and Gain uses 0.0 to 0.5 in the formula. Positive Spin
produces Topspin (Lower faster); negative Spin produces Backspin (Upper
faster).

For nonzero Speed, each wheel has a 10% minimum. The firmware reduces the
requested differential near the minimum/maximum boundaries so the mean Speed
is preserved without independently clipping either wheel. At 100% Speed,
there is no remaining headroom for differential, so the effective shot is
Flat regardless of the requested Spin.

Sweep and Feeder retain their original 0%-100%, ±10%, and Stop controls.

### Feeder interlock

After a Speed, Spin, or Gain change, an active Feeder is held at 0% for two
seconds, then restored to its requested duty. The PWA shows this temporary
interlock explicitly.

## 3. BLE command mapping

The PWA connects to:

- Service: `ba11ac41-1000-4000-8000-000000000001`
- Command: `ba11ac41-1000-4000-8000-000000000002`
- Status: `ba11ac41-1000-4000-8000-000000000003`

The primary launcher command is atomic:

```text
[0x0A, speed:u8, spin:i8, gain:u8]
```

Examples:

```text
50% Flat, 30% gain:          0A 32 00 1E
50% full Topspin, 30% gain: 0A 32 64 1E
50% 50% Backspin, 30% gain: 0A 32 CE 1E
Stop throwing wheels:       0A 00 00 1E
```

Spin is a signed 8-bit value; `CE` is -50 in two's-complement form.

The PWA throttles slider writes to one update after 75 ms of inactivity and
sends `[0x0B]` once per second as a heartbeat. If the firmware receives no
control command or heartbeat for three seconds while the launcher or Feeder
is requested, it stops both throwing wheels and the Feeder.

Feeder and Sweep continue using `[0x01, motor ID, target percentage]`, where
Feeder is ID `2` and Sweep is ID `3`.

The app subscribes to Status and treats the firmware-reported Speed, Spin,
Gain, actual Upper/Lower duties, feeder-interlock state, and timeout state as
authoritative.

## 4. Vertical placeholders

The two vertical buttons should:

- Be visibly gray or outlined.
- Include the word **PLACEHOLDER** directly in their labels.
- Use `disabled` HTML attributes.
- Never invoke a BLE function.
- Never write to the Command characteristic.
- Show a short note explaining that vertical control is not implemented.

This prevents users from mistaking an inactive control for a failed command.

## 5. Connection behavior

### Disconnected

- Display `Disconnected`.
- Enable only the Connect button.
- Disable all operational motor buttons.
- Display motor values as unavailable rather than assuming 0%.

### Connecting

- Display `Connecting…`.
- Prevent duplicate connection attempts.

### Connected

- Subscribe to status notifications.
- Populate all displayed duty targets from the ESP32.
- Enable motor controls.
- Change Connect to Disconnect.

### Unexpected disconnection

- Immediately disable every control.
- Display `Connection lost`.
- Do not silently claim that motors stopped.
- The ESP32 independently begins its configured ramp-down on disconnect.

## 6. Emergency stop

Although not part of the requested per-motor controls, retaining one
permanent red **EMERGENCY STOP** button is strongly recommended.

It sends:

```text
05
```

After activation:

- Disable normal controls.
- Display `EMERGENCY STOP ACTIVE`.
- Offer a separate deliberate **Clear Emergency Stop** button sending `06`.

This button should remain visually separate from ordinary Stop buttons.

## 7. Minimal project structure

```text
repository root/
├── index.html        Single application screen
├── styles.css        Minimal responsive styling
├── app.js            UI state, Speed/Spin controls, and heartbeat
├── ble.js            Web Bluetooth and protocol logic
├── manifest.json     Home-screen installation metadata
├── service-worker.js Offline caching of the application shell
└── icons/
    ├── icon-192.png
    └── icon-512.png
```

No framework, build system, backend, database, or dependency manager is
necessary. Plain HTML, CSS, and JavaScript are sufficient.

## 8. Deployment

The PWA is deployed through GitHub Pages at:

<https://injoom.github.io/ball-machine/>

Web Bluetooth requires this secure HTTPS context:

- Open the deployed site in Chrome on Android.
- Select **Install app** or **Add to Home screen**.
- The application shell can work offline after installation.
- BLE connection still requires a user action such as pressing Connect.

## 9. Implementation stages

1. Create the single-screen static layout.
2. Add application state, Speed/Spin/Gain sliders, presets, and retained
   Feeder/Sweep 10% stepping.
3. Add BLE discovery and connection.
4. Add command encoding and writes.
5. Decode and display status notifications.
6. Add disconnection and error handling.
7. Add the emergency-stop workflow.
8. Add the manifest and offline service worker.
9. Test against the ESP32 using Chrome on Android.

## 10. Acceptance criteria

- All controls fit on one vertically scrolling screen.
- No menus or secondary screens exist.
- Speed accepts 0%-100%, Spin accepts -100% to +100%, and Gain accepts 0%-50%.
- Slider writes are debounced to 75 ms and the PWA sends a one-second
  heartbeat while connected.
- Upper/Lower actual duties never exceed 100% or fall below 10% while Speed is
  nonzero.
- Sweep/Feeder never display or request over 100%.
- Launcher Stop sends Speed 0%; Sweep/Feeder Stop affects only its associated
  motor.
- Feeder pause and command-timeout states are clearly visible.
- Vertical buttons are unmistakably placeholders and send nothing.
- Controls cannot send commands while disconnected.
- ESP32 status notifications correct the displayed values.
- Emergency stop is always immediately accessible while connected.
