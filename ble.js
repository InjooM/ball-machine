// Web Bluetooth transport + protocol encode/decode for the Ball Machine
// GATT service. No framework; exposes a small global object (BallMachineBLE)
// so app.js can stay focused on UI state.
//
// Protocol reference: docs/PROJECT_REQUIREMENTS_AND_DEVELOPMENT.md section 5.
(function () {
  "use strict";

  const SERVICE_UUID = "ba11ac41-1000-4000-8000-000000000001";
  const COMMAND_CHARACTERISTIC_UUID = "ba11ac41-1000-4000-8000-000000000002";
  const STATUS_CHARACTERISTIC_UUID = "ba11ac41-1000-4000-8000-000000000003";
  const DEVICE_NAME = "BallMachine";

  const CMD_SET_DUTY = 0x01;
  const CMD_EMERGENCY_STOP = 0x05;
  const CMD_CLEAR_EMERGENCY_STOP = 0x06;
  const CMD_SET_LAUNCHER_MIX = 0x0a;
  const CMD_HEARTBEAT = 0x0b;

  // Byte offsets into the packed little-endian status struct emitted by
  // main/ble_service.c's ble_status_t. Keep in sync with that struct.
  const STATUS_OFFSETS = {
    emergencyStopped: 0, // u8
    verticalHomed: 1, // u8
    verticalAngleDeg: 2, // f32
    verticalDirection: 6, // u8
    verticalDutyPercent: 7, // u8
    dutyUpperPercent: 8, // u8
    dutyLowerPercent: 9, // u8
    dutyFeederPercent: 10, // u8
    dutySweepPercent: 11, // u8
  };
  const BASE_STATUS_LENGTH = 12;
  const EXTENDED_STATUS_LENGTH = 18;

  let device = null;
  let commandCharacteristic = null;
  let statusCharacteristic = null;
  let writeQueue = Promise.resolve();

  // Set by app.js; called whenever a status notification arrives or the
  // initial read-after-connect completes.
  let onStatus = function () {};
  // Called when the device disconnects, whether requested or unexpected.
  let onDisconnected = function () {};

  function isSupported() {
    return typeof navigator !== "undefined" && !!navigator.bluetooth;
  }

  function decodeStatus(dataView) {
    if (dataView.byteLength < BASE_STATUS_LENGTH) {
      return null;
    }
    const status = {
      emergencyStopped: dataView.getUint8(STATUS_OFFSETS.emergencyStopped) !== 0,
      verticalHomed: dataView.getUint8(STATUS_OFFSETS.verticalHomed) !== 0,
      verticalAngleDeg: dataView.getFloat32(STATUS_OFFSETS.verticalAngleDeg, true),
      verticalDirection: dataView.getUint8(STATUS_OFFSETS.verticalDirection),
      verticalDutyPercent: dataView.getUint8(STATUS_OFFSETS.verticalDutyPercent),
      dutyUpperPercent: dataView.getUint8(STATUS_OFFSETS.dutyUpperPercent),
      dutyLowerPercent: dataView.getUint8(STATUS_OFFSETS.dutyLowerPercent),
      dutyFeederPercent: dataView.getUint8(STATUS_OFFSETS.dutyFeederPercent),
      dutySweepPercent: dataView.getUint8(STATUS_OFFSETS.dutySweepPercent),
      supportsLauncherMix: dataView.byteLength >= EXTENDED_STATUS_LENGTH,
    };
    if (status.supportsLauncherMix) {
      status.launcherSpeedPercent = dataView.getUint8(12);
      status.launcherSpinPercent = dataView.getInt8(13);
      status.launcherGainPercent = dataView.getUint8(14);
      status.requestedFeederDutyPercent = dataView.getUint8(15);
      status.feederInterlocked = dataView.getUint8(16) !== 0;
      status.commandTimedOut = dataView.getUint8(17) !== 0;
    }
    return status;
  }

  function handleStatusNotification(event) {
    const status = decodeStatus(event.target.value);
    if (status) {
      onStatus(status);
    }
  }

  function handleGattDisconnected() {
    commandCharacteristic = null;
    statusCharacteristic = null;
    writeQueue = Promise.resolve();
    onDisconnected();
  }

  async function writeCommand(bytes) {
    const payload = Uint8Array.from(bytes);
    const operation = async function () {
      if (!commandCharacteristic) {
        throw new Error("Not connected");
      }
      if (
        commandCharacteristic.properties.write &&
        commandCharacteristic.writeValueWithResponse
      ) {
        await commandCharacteristic.writeValueWithResponse(payload);
      } else if (
        commandCharacteristic.properties.writeWithoutResponse &&
        commandCharacteristic.writeValueWithoutResponse
      ) {
        await commandCharacteristic.writeValueWithoutResponse(payload);
      } else {
        await commandCharacteristic.writeValue(payload);
      }
    };
    writeQueue = writeQueue.catch(function () {}).then(operation);
    return writeQueue;
  }

  async function connect() {
    if (!isSupported()) {
      throw new Error("Web Bluetooth is not supported in this browser");
    }

    device = await navigator.bluetooth.requestDevice({
      filters: [{ name: DEVICE_NAME }],
      optionalServices: [SERVICE_UUID],
    });
    device.addEventListener("gattserverdisconnected", handleGattDisconnected);

    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(SERVICE_UUID);
    commandCharacteristic = await service.getCharacteristic(
      COMMAND_CHARACTERISTIC_UUID
    );
    statusCharacteristic = await service.getCharacteristic(
      STATUS_CHARACTERISTIC_UUID
    );

    statusCharacteristic.addEventListener(
      "characteristicvaluechanged",
      handleStatusNotification
    );
    await statusCharacteristic.startNotifications();

    // Populate initial values immediately rather than waiting up to 500ms
    // for the first notification.
    const initial = await statusCharacteristic.readValue();
    const status = decodeStatus(initial);
    if (status) {
      onStatus(status);
    }
  }

  function disconnect() {
    if (device && device.gatt && device.gatt.connected) {
      device.gatt.disconnect();
    }
  }

  async function setDuty(motorId, dutyPercent) {
    const clamped = Math.max(0, Math.min(100, Math.round(dutyPercent)));
    await writeCommand([CMD_SET_DUTY, motorId, clamped]);
  }

  async function emergencyStop() {
    await writeCommand([CMD_EMERGENCY_STOP]);
  }

  async function clearEmergencyStop() {
    await writeCommand([CMD_CLEAR_EMERGENCY_STOP]);
  }

  async function setLauncherMix(speedPercent, spinPercent, gainPercent) {
    const speed = Math.max(0, Math.min(100, Math.round(speedPercent)));
    const spin = Math.max(-100, Math.min(100, Math.round(spinPercent)));
    const gain = Math.max(0, Math.min(50, Math.round(gainPercent)));
    await writeCommand([
      CMD_SET_LAUNCHER_MIX,
      speed,
      spin < 0 ? 256 + spin : spin,
      gain,
    ]);
  }

  async function heartbeat() {
    await writeCommand([CMD_HEARTBEAT]);
  }

  window.BallMachineBLE = {
    isSupported: isSupported,
    connect: connect,
    disconnect: disconnect,
    setDuty: setDuty,
    emergencyStop: emergencyStop,
    clearEmergencyStop: clearEmergencyStop,
    setLauncherMix: setLauncherMix,
    heartbeat: heartbeat,
    get onStatus() {
      return onStatus;
    },
    set onStatus(handler) {
      onStatus = handler;
    },
    get onDisconnected() {
      return onDisconnected;
    },
    set onDisconnected(handler) {
      onDisconnected = handler;
    },
  };
})();
