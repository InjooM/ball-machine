# Bare-Bones PWA Design Plan

This is the design plan for the installable Progressive Web App (PWA) that
provides a minimal, Android-installable Web Bluetooth control surface for the
ball machine, as an alternative to a native Android application or test tools
like nRF Connect. See
[PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md](PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md)
for why this approach was selected.

The implementation lives in [pwa/](../pwa).
The deployed PWA is available at
<https://injoom.github.io/ball-machine/>.

## 1. Single-screen interface

No navigation menus, settings pages, or accounts.

```text
BALL MACHINE

[ Connect to BallMachine ]
Status: Disconnected

Upper Motor                 0%
[ -10% ] [ STOP ] [ +10% ]

Lower Motor                 0%
[ -10% ] [ STOP ] [ +10% ]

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

## 2. Motor behavior

| Motor | Minimum | Maximum | Step |
|---|---:|---:|---:|
| Upper | 0% | 100% | 10% |
| Lower | 0% | 100% | 10% |
| Sweep | 0% | 100% | 10% |
| Feeder | 0% | 100% | 10% |

All four motors are capped at 100% by the firmware.

### Increase

1. Add 10 to the displayed target.
2. Clamp it to the motor's maximum.
3. Send `CMD_SET_DUTY`.
4. Update the display after the write succeeds.

### Decrease

1. Subtract 10.
2. Clamp it to 0.
3. Send `CMD_SET_DUTY`.

### Stop

Send a target duty of 0%. The ESP32 performs its configured ramp-down
(`PWM_RAMP_FULL_SCALE_MS` in `main/pin_config.h`, currently 2 seconds).

## 3. BLE command mapping

The PWA connects to:

- Service: `ba11ac41-1000-4000-8000-000000000001`
- Command: `ba11ac41-1000-4000-8000-000000000002`
- Status: `ba11ac41-1000-4000-8000-000000000003`

Each motor command is:

```text
[0x01, motor ID, target percentage]
```

Motor IDs:

- Upper: `0`
- Lower: `1`
- Feeder: `2`
- Sweep: `3`

Examples:

```text
Upper 50%:  01 00 32
Lower 30%:  01 01 1E
Sweep stop: 01 03 00
```

The app should subscribe to the Status characteristic and treat its reported
duty values as authoritative.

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
pwa/
├── index.html        Single application screen
├── styles.css        Minimal responsive styling
├── app.js            UI state and event handlers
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
2. Add application state and 10% stepping.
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
- Each functional motor changes in exact 10% increments.
- Upper/Lower never display or request over 100%.
- Sweep/Feeder never display or request over 100%.
- Stop sends 0% only for its associated motor.
- Vertical buttons are unmistakably placeholders and send nothing.
- Controls cannot send commands while disconnected.
- ESP32 status notifications correct the displayed values.
- Emergency stop is always immediately accessible while connected.
