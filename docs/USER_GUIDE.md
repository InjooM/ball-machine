# Ball Machine Quick User Guide

This guide explains how to control the ball machine from an Android phone and
how to install a firmware update over the air (OTA).

## Before you start

You need:

- An Android phone with Bluetooth and Wi-Fi.
- Google Chrome on the phone.
- The ball machine powered on with the ESP32 firmware already installed.
- For an OTA update, a trusted `ball_machine.bin` firmware file.

> **Safety:** Keep people, animals, clothing, and loose objects away from all
> motors and moving parts. Test at low speed first. Be ready to disconnect
> power. The software emergency stop is useful, but it is not a replacement
> for a physical power cutoff.

## Part 1: Open or install the PWA

The PWA is hosted securely through GitHub Pages at:

<https://injoom.github.io/ball-machine/>

1. Open that address in **Chrome on Android**.
2. To install it like an app, open Chrome's menu and choose **Install app** or
   **Add to Home screen**.
3. Open **Ball Machine** from the new home-screen icon.

Installation is optional. You can also use the PWA directly in Chrome.
Do not open copied PWA files directly or through an ordinary HTTP address;
Chrome requires the secure HTTPS GitHub Pages address to use Bluetooth.

## Part 2: Connect to the ESP32

1. Turn on the ball machine.
2. Make sure Bluetooth is enabled on the phone.
3. Open the Ball Machine PWA.
4. Press **Connect to BallMachine**.
5. Chrome will open its Bluetooth device picker.
6. Select **BallMachine**, then approve the connection if Chrome asks.
7. Wait for the page to show **Status: Connected**.

The motor readings will change from `--%` to their current values. Motor
buttons remain disabled until the connection is ready.

If `BallMachine` does not appear:

- Make sure the ESP32 is powered.
- Move the phone closer to the ESP32.
- Make sure another phone or BLE app is not already connected.
- Turn the ESP32 off and back on, then try again.
- Confirm that you are using Chrome on Android and this exact address:
  <https://injoom.github.io/ball-machine/>.

## Part 3: Operate the machine

### Throwing-wheel Speed and Spin

The Upper and Lower throwing wheels are controlled together:

- **Speed** controls their average power from 0% to 100%.
- **Spin** controls the difference between the two wheels:
  - **Flat (0%)** runs them at approximately the same duty.
  - **Topspin (+)** makes the Lower wheel run faster.
  - **Backspin / Slice (-)** makes the Upper wheel run faster.
- **Spin strength** controls how strongly the Spin setting changes the wheel
  difference. It starts at 30% and can be adjusted from 0% to 50%.
- **Slice**, **Flat**, **Topspin**, and **Heavy** are quick Spin presets.
- **STOP THROWING WHEELS** sets Speed to 0%.

The app displays the resulting **Upper wheel** and **Lower wheel** duties
under the sliders. These values may not match the simple raw calculation near
minimum or maximum Speed:

- A nonzero Speed uses at least 10% duty so a wheel is not intentionally
  commanded below the configured startup threshold.
- Near 10% or 100% Speed, the ESP32 automatically reduces available Spin so
  both wheels remain between 10% and 100% while preserving the requested
  average Speed.

Start with a low Speed, Flat Spin, and the default 30% Spin strength. Increase
one setting at a time and test with the launch area clear.

### Sweep and Feeder

Sweep and Feeder each retain three buttons:

- **+10%** increases its requested speed by 10 percentage points.
- **-10%** decreases its requested speed by 10 percentage points.
- **STOP** requests 0% for that motor only.

The motors change speed gradually rather than instantly. A normal stop can
therefore take about two seconds to ramp fully down from 100%.

When Speed, Spin, or Spin strength changes while the Feeder is running, the
ESP32 pauses the Feeder for two seconds so the throwing wheels can spin up.
The page displays **Feeder paused while throwing wheels spin up** during this
delay, then restores the requested Feeder duty.

### Duty limits

| Motor | Available range |
| --- | ---: |
| Throwing-wheel Speed | 0%-100% |
| Spin | -100% to +100% |
| Spin strength | 0%-50% |
| Sweep | 0%-100% |
| Feeder | 0%-100% |

Recommended startup order:

1. Make sure the launch area is clear.
2. Set Spin to **Flat** and Speed to a low value.
3. Increase one setting at a time.
4. Observe the machine after every change.
5. Use **STOP THROWING WHEELS** and the individual Feeder/Sweep Stop buttons
   when finished.

### Vertical Angle Motor

The two Vertical Angle Motor buttons are marked **PLACEHOLDER** and are
intentionally disabled. They do not move the motor or send any command.

### Emergency stop

Press the red **EMERGENCY STOP** button when all motors must stop immediately.
This:

- immediately commands every motor output to zero;
- locks out ordinary motor controls; and
- displays **EMERGENCY STOP ACTIVE**.

Only press **Clear Emergency Stop** after:

1. the machine has fully stopped;
2. the cause of the problem has been corrected; and
3. the area is safe again.

Clearing the emergency stop does **not** automatically restart the motors.

### Disconnecting

Press **Disconnect** when finished. If the Bluetooth connection is lost
unexpectedly, the page displays **Connection lost** and disables its controls.
The ESP32 independently begins a normal motor ramp-down.

The PWA also sends a safety heartbeat once per second. If the ESP32 receives
no heartbeat or control command for three seconds while the throwing wheels
or Feeder are requested, it stops those motors and the page displays
**CONTROL LINK TIMED OUT**. Move a control again only after confirming the
phone connection and machine area are safe.

Do not assume that an unresponsive phone has stopped the machine. Use the
physical power cutoff if the machine does not respond as expected.

## Part 4: Update the ESP32 over the air

OTA updating is separate from the PWA motor controls. The current PWA does
**not** contain an **Enter OTA Mode** button. Use the free **nRF Connect for
Mobile** Android app to send the OTA command.

Before updating:

- Stop the machine and clear the area.
- Keep the ESP32 powered throughout the update.
- Use only a trusted `ball_machine.bin` built for this project and its correct
  ESP32 hardware/partition layout.
- Keep a USB cable available in case recovery is needed.

### Step A: Put the ESP32 into OTA mode

1. Install and open **nRF Connect for Mobile** on Android.
2. Scan for nearby Bluetooth devices.
3. Select **BallMachine** and press **Connect**.
4. Open the service:
   `ba11ac41-1000-4000-8000-000000000001`
5. Find the writable command characteristic:
   `ba11ac41-1000-4000-8000-000000000002`
6. Choose **Write**.
7. Select a hexadecimal/byte-array input format.
8. Enter:

   ```text
   09
   ```

9. Send the value.

The ESP32 immediately emergency-stops the motors, disconnects Bluetooth, and
starts its update Wi-Fi network. Losing the nRF Connect connection at this
point is expected.

### Step B: Join the update Wi-Fi

1. Open the phone's Wi-Fi settings.
2. Join:

   ```text
   BallMachine-Update
   ```

3. Enter the current development password:

   ```text
   ballmachine
   ```

4. Android may warn that this network has no internet. Choose the option to
   stay connected or use the network anyway.

### Step C: Upload the firmware

1. Open Chrome.
2. Browse to:

   ```text
   http://192.168.4.1/
   ```

   This page intentionally uses HTTP because it is served directly by the
   ESP32 on its private update network.

3. Press **Choose File** and select the trusted `ball_machine.bin`.
4. Press **Upload**.
5. Do not turn off the ESP32, leave the Wi-Fi network, close the page, or
   operate the machine while the upload is running.
6. Wait for **Update successful. Rebooting...**

The ESP32 reboots automatically. Its update Wi-Fi disappears and
`BallMachine` begins advertising over Bluetooth again when startup succeeds.

Reconnect the phone to its normal Wi-Fi network, reopen the PWA, and connect
to `BallMachine`. The PWA address is:
<https://injoom.github.io/ball-machine/>.

### Cancel without updating

While connected to `BallMachine-Update`, open:

```text
http://192.168.4.1/cancel
```

The ESP32 reboots into its current firmware without installing a new file.

### If the update fails

- If the page reports an error but the update Wi-Fi remains visible, return to
  `http://192.168.4.1/` and retry with the correct file.
- If the phone switched back to mobile data or another Wi-Fi network, reconnect
  to `BallMachine-Update`.
- If the update network disappears unexpectedly, power-cycle the ESP32 and
  confirm whether `BallMachine` returns over Bluetooth.
- If the ESP32 no longer boots or advertises, recover it by flashing over USB.

The bootloader is configured to roll back when a newly installed image cannot
complete normal startup, but USB recovery should still be available.

## Important limitations

- BLE control currently has no pairing or authentication. Use the machine only
  in a private, trusted area.
- The OTA Wi-Fi uses a shared development password and unsigned HTTP uploads.
  Do not enter OTA mode in an untrusted area.
- Vertical-angle controls in the PWA are placeholders.
- The vertical mechanism has no position sensor or physical limit switch.
- The PWA and OTA workflow still require end-to-end testing on the final
  physical machine and Android phone before operational use.
