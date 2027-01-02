// UI state and event wiring for the Ball Machine PWA. Talks to the ESP32
// only through window.BallMachineBLE (see ble.js); this file has no
// Bluetooth-specific logic of its own.
(function () {
  "use strict";

  const MOTOR_LIMITS = {
    0: { max: 100, label: "Upper Motor" },
    1: { max: 100, label: "Lower Motor" },
    2: { max: 100, label: "Feeder Motor" },
    3: { max: 100, label: "Sweep Motor" },
  };
  const DUTY_STEP = 10;

  const connectBtn = document.getElementById("connect-btn");
  const connectionStatusEl = document.getElementById("connection-status");
  const estopBtn = document.getElementById("estop-btn");
  const clearEstopBtn = document.getElementById("clear-estop-btn");
  const estopStatusEl = document.getElementById("estop-status");

  const motorCards = Array.from(document.querySelectorAll(".motor-card[data-motor]"));

  let isConnected = false;
  let isEmergencyStopped = false;

  function motorCard(motorId) {
    return motorCards.find((card) => card.dataset.motor === String(motorId));
  }

  function setMotorButtonsEnabled(enabled) {
    motorCards.forEach((card) => {
      card.querySelectorAll("button").forEach((btn) => {
        btn.disabled = !enabled;
      });
    });
  }

  function setMotorDisplay(motorId, percent) {
    const card = motorCard(motorId);
    if (!card) {
      return;
    }
    const display = card.querySelector(".duty-display");
    display.textContent = percent === null ? "--" : String(percent);
  }

  function setConnectionUi(state) {
    // state: "disconnected" | "connecting" | "connected" | "lost"
    connectionStatusEl.classList.remove("connected", "error");
    switch (state) {
      case "connecting":
        connectBtn.disabled = true;
        connectBtn.textContent = "Connecting...";
        connectionStatusEl.textContent = "Status: Connecting...";
        break;
      case "connected":
        isConnected = true;
        connectBtn.disabled = false;
        connectBtn.textContent = "Disconnect";
        connectionStatusEl.textContent = "Status: Connected";
        connectionStatusEl.classList.add("connected");
        setMotorButtonsEnabled(!isEmergencyStopped);
        estopBtn.disabled = false;
        clearEstopBtn.disabled = !isEmergencyStopped;
        break;
      case "lost":
        isConnected = false;
        connectBtn.disabled = false;
        connectBtn.textContent = "Connect to BallMachine";
        connectionStatusEl.textContent = "Connection lost";
        connectionStatusEl.classList.add("error");
        setMotorButtonsEnabled(false);
        estopBtn.disabled = true;
        clearEstopBtn.disabled = true;
        motorCards.forEach((card) => setMotorDisplay(card.dataset.motor, null));
        break;
      case "disconnected":
      default:
        isConnected = false;
        connectBtn.disabled = false;
        connectBtn.textContent = "Connect to BallMachine";
        connectionStatusEl.textContent = "Status: Disconnected";
        setMotorButtonsEnabled(false);
        estopBtn.disabled = true;
        clearEstopBtn.disabled = true;
        motorCards.forEach((card) => setMotorDisplay(card.dataset.motor, null));
        break;
    }
  }

  function setEmergencyStopUi(active) {
    isEmergencyStopped = active;
    estopStatusEl.hidden = !active;
    // Normal motor controls are blocked while the firmware's emergency-stop
    // latch is active; only Clear Emergency Stop is usable.
    if (isConnected) {
      setMotorButtonsEnabled(!active);
      clearEstopBtn.disabled = !active;
    }
  }

  function applyStatus(status) {
    setMotorDisplay(0, status.dutyUpperPercent);
    setMotorDisplay(1, status.dutyLowerPercent);
    setMotorDisplay(2, status.dutyFeederPercent);
    setMotorDisplay(3, status.dutySweepPercent);
    setEmergencyStopUi(status.emergencyStopped);
  }

  function currentDisplayedPercent(motorId) {
    const card = motorCard(motorId);
    const text = card.querySelector(".duty-display").textContent;
    const parsed = parseInt(text, 10);
    return Number.isNaN(parsed) ? 0 : parsed;
  }

  async function sendDutyChange(motorId, delta) {
    const limits = MOTOR_LIMITS[motorId];
    const current = currentDisplayedPercent(motorId);
    const target = Math.max(0, Math.min(limits.max, current + delta));
    try {
      await window.BallMachineBLE.setDuty(Number(motorId), target);
      // Optimistic update; the next status notification will correct this
      // if the firmware's actual value differs.
      setMotorDisplay(motorId, target);
    } catch (err) {
      console.error("Failed to set duty for motor " + motorId, err);
      connectionStatusEl.textContent = "Command failed: " + err.message;
      connectionStatusEl.classList.add("error");
    }
  }

  function wireMotorCard(card) {
    const motorId = card.dataset.motor;
    card.querySelector(".inc-btn").addEventListener("click", () => {
      sendDutyChange(motorId, DUTY_STEP);
    });
    card.querySelector(".dec-btn").addEventListener("click", () => {
      sendDutyChange(motorId, -DUTY_STEP);
    });
    card.querySelector(".stop-btn").addEventListener("click", async () => {
      try {
        await window.BallMachineBLE.setDuty(Number(motorId), 0);
        setMotorDisplay(motorId, 0);
      } catch (err) {
        console.error("Failed to stop motor " + motorId, err);
        connectionStatusEl.textContent = "Command failed: " + err.message;
        connectionStatusEl.classList.add("error");
      }
    });
  }

  motorCards.forEach(wireMotorCard);

  connectBtn.addEventListener("click", async () => {
    if (isConnected) {
      window.BallMachineBLE.disconnect();
      setConnectionUi("disconnected");
      return;
    }

    if (!window.BallMachineBLE.isSupported()) {
      connectionStatusEl.textContent =
        "Status: Web Bluetooth is not supported in this browser";
      connectionStatusEl.classList.add("error");
      return;
    }

    setConnectionUi("connecting");
    try {
      await window.BallMachineBLE.connect();
      setConnectionUi("connected");
    } catch (err) {
      console.error("Connection failed", err);
      setConnectionUi("disconnected");
      connectionStatusEl.textContent = "Connection failed: " + err.message;
      connectionStatusEl.classList.add("error");
    }
  });

  estopBtn.addEventListener("click", async () => {
    try {
      await window.BallMachineBLE.emergencyStop();
      setEmergencyStopUi(true);
    } catch (err) {
      console.error("Emergency stop failed", err);
      connectionStatusEl.textContent = "Emergency stop failed: " + err.message;
      connectionStatusEl.classList.add("error");
    }
  });

  clearEstopBtn.addEventListener("click", async () => {
    try {
      await window.BallMachineBLE.clearEmergencyStop();
      setEmergencyStopUi(false);
    } catch (err) {
      console.error("Clear emergency stop failed", err);
      connectionStatusEl.textContent =
        "Clear emergency stop failed: " + err.message;
      connectionStatusEl.classList.add("error");
    }
  });

  window.BallMachineBLE.onStatus = applyStatus;
  window.BallMachineBLE.onDisconnected = () => setConnectionUi("lost");

  setConnectionUi("disconnected");

  if ("serviceWorker" in navigator) {
    window.addEventListener("load", () => {
      navigator.serviceWorker.register("service-worker.js").catch((err) => {
        console.warn("Service worker registration failed", err);
      });
    });
  }
})();
