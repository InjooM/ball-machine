// UI state and event wiring for the Ball Machine PWA. Talks to the ESP32
// only through window.BallMachineBLE (see ble.js).
(function () {
  "use strict";

  const MOTOR_LIMITS = {
    2: { max: 100, label: "Feeder Motor" },
    3: { max: 100, label: "Sweep Motor" },
  };
  const DUTY_STEP = 10;
  const LAUNCHER_WRITE_DEBOUNCE_MS = 75;
  const HEARTBEAT_INTERVAL_MS = 1000;

  const connectBtn = document.getElementById("connect-btn");
  const connectionStatusEl = document.getElementById("connection-status");
  const speedSlider = document.getElementById("speed-slider");
  const spinSlider = document.getElementById("spin-slider");
  const gainSlider = document.getElementById("gain-slider");
  const speedValue = document.getElementById("speed-value");
  const spinValue = document.getElementById("spin-value");
  const gainValue = document.getElementById("gain-value");
  const upperDutyDisplay = document.getElementById("upper-duty-display");
  const lowerDutyDisplay = document.getElementById("lower-duty-display");
  const launcherStopBtn = document.getElementById("launcher-stop-btn");
  const launcherNote = document.getElementById("launcher-note");
  const spinPresetButtons = Array.from(
    document.querySelectorAll("#spin-presets button")
  );
  const feederInterlockStatus = document.getElementById(
    "feeder-interlock-status"
  );
  const estopBtn = document.getElementById("estop-btn");
  const clearEstopBtn = document.getElementById("clear-estop-btn");
  const estopStatusEl = document.getElementById("estop-status");
  const controlTimeoutStatus = document.getElementById(
    "control-timeout-status"
  );
  const motorCards = Array.from(
    document.querySelectorAll(".motor-card[data-motor]")
  );

  let isConnected = false;
  let isEmergencyStopped = false;
  let supportsLauncherMix = false;
  let intentionalDisconnect = false;
  let launcherWriteTimer = null;
  let launcherWritePending = false;
  let heartbeatTimer = null;

  function motorCard(motorId) {
    return motorCards.find((card) => card.dataset.motor === String(motorId));
  }

  function setConnectionMessage(message, isError) {
    connectionStatusEl.textContent = message;
    connectionStatusEl.classList.toggle("error", !!isError);
    connectionStatusEl.classList.toggle(
      "connected",
      !isError && message === "Status: Connected"
    );
  }

  function reportCommandError(prefix, error) {
    console.error(prefix, error);
    setConnectionMessage(prefix + ": " + error.message, true);
  }

  function setMotorDisplay(motorId, percent) {
    const card = motorCard(motorId);
    if (!card) {
      return;
    }
    card.querySelector(".duty-display").textContent =
      percent === null ? "--" : String(percent);
  }

  function setOperationalControlsEnabled() {
    const enabled = isConnected && !isEmergencyStopped;
    motorCards.forEach((card) => {
      card.querySelectorAll("button").forEach((button) => {
        button.disabled = !enabled;
      });
    });

    const launcherEnabled = enabled && supportsLauncherMix;
    [speedSlider, spinSlider, gainSlider, launcherStopBtn].forEach(
      (control) => {
        control.disabled = !launcherEnabled;
      }
    );
    spinPresetButtons.forEach((button) => {
      button.disabled = !launcherEnabled;
    });
  }

  function stopHeartbeat() {
    if (heartbeatTimer !== null) {
      clearInterval(heartbeatTimer);
      heartbeatTimer = null;
    }
  }

  function startHeartbeat() {
    stopHeartbeat();
    if (!supportsLauncherMix) {
      return;
    }
    heartbeatTimer = setInterval(() => {
      window.BallMachineBLE.heartbeat().catch((error) => {
        console.warn("Heartbeat write failed", error);
      });
    }, HEARTBEAT_INTERVAL_MS);
  }

  function clearDisconnectedValues() {
    motorCards.forEach((card) => setMotorDisplay(card.dataset.motor, null));
    speedValue.textContent = "--%";
    spinValue.textContent = "--";
    gainValue.textContent = "--";
    upperDutyDisplay.textContent = "--%";
    lowerDutyDisplay.textContent = "--%";
    feederInterlockStatus.hidden = true;
    controlTimeoutStatus.hidden = true;
  }

  function setConnectionUi(state) {
    connectionStatusEl.classList.remove("connected", "error");
    switch (state) {
      case "connecting":
        connectBtn.disabled = true;
        connectBtn.textContent = "Connecting...";
        setConnectionMessage("Status: Connecting...", false);
        break;
      case "connected":
        isConnected = true;
        connectBtn.disabled = false;
        connectBtn.textContent = "Disconnect";
        setConnectionMessage("Status: Connected", false);
        setOperationalControlsEnabled();
        estopBtn.disabled = false;
        clearEstopBtn.disabled = !isEmergencyStopped;
        startHeartbeat();
        break;
      case "lost":
        isConnected = false;
        supportsLauncherMix = false;
        connectBtn.disabled = false;
        connectBtn.textContent = "Connect to BallMachine";
        setConnectionMessage("Connection lost", true);
        stopHeartbeat();
        clearDisconnectedValues();
        setOperationalControlsEnabled();
        estopBtn.disabled = true;
        clearEstopBtn.disabled = true;
        break;
      case "disconnected":
      default:
        isConnected = false;
        supportsLauncherMix = false;
        connectBtn.disabled = false;
        connectBtn.textContent = "Connect to BallMachine";
        setConnectionMessage("Status: Disconnected", false);
        stopHeartbeat();
        clearDisconnectedValues();
        setOperationalControlsEnabled();
        estopBtn.disabled = true;
        clearEstopBtn.disabled = true;
        break;
    }
  }

  function setEmergencyStopUi(active) {
    isEmergencyStopped = active;
    estopStatusEl.hidden = !active;
    if (isConnected) {
      setOperationalControlsEnabled();
      clearEstopBtn.disabled = !active;
    }
  }

  function spinDescription(spin) {
    if (spin === 0) {
      return "Flat (0%)";
    }
    return (spin > 0 ? "Topspin +" : "Backspin ") + spin + "%";
  }

  function renderLauncherInputs() {
    speedValue.textContent = speedSlider.value + "%";
    spinValue.textContent = spinDescription(Number(spinSlider.value));
    gainValue.textContent = gainSlider.value + "%";
  }

  function applyStatus(status) {
    upperDutyDisplay.textContent = status.dutyUpperPercent + "%";
    lowerDutyDisplay.textContent = status.dutyLowerPercent + "%";
    setMotorDisplay(3, status.dutySweepPercent);

    supportsLauncherMix = status.supportsLauncherMix;
    if (supportsLauncherMix) {
      if (!launcherWritePending) {
        speedSlider.value = status.launcherSpeedPercent;
        spinSlider.value = status.launcherSpinPercent;
        gainSlider.value = status.launcherGainPercent;
        renderLauncherInputs();
      }
      setMotorDisplay(2, status.requestedFeederDutyPercent);
      feederInterlockStatus.hidden = !status.feederInterlocked;
      controlTimeoutStatus.hidden = !status.commandTimedOut;
      launcherNote.textContent =
        "The ESP32 limits spin near minimum and maximum speed.";
    } else {
      setMotorDisplay(2, status.dutyFeederPercent);
      launcherNote.textContent =
        "Update the ESP32 firmware to enable Speed and Spin controls.";
    }

    setEmergencyStopUi(status.emergencyStopped);
    setOperationalControlsEnabled();
  }

  function currentDisplayedPercent(motorId) {
    const text = motorCard(motorId).querySelector(".duty-display").textContent;
    const parsed = parseInt(text, 10);
    return Number.isNaN(parsed) ? 0 : parsed;
  }

  async function sendDutyChange(motorId, delta) {
    const current = currentDisplayedPercent(motorId);
    const target = Math.max(
      0,
      Math.min(MOTOR_LIMITS[motorId].max, current + delta)
    );
    try {
      await window.BallMachineBLE.setDuty(Number(motorId), target);
      setMotorDisplay(motorId, target);
    } catch (error) {
      reportCommandError("Failed to set " + MOTOR_LIMITS[motorId].label, error);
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
      } catch (error) {
        reportCommandError("Failed to stop " + MOTOR_LIMITS[motorId].label, error);
      }
    });
  }

  async function sendLauncherMix() {
    if (!isConnected || !supportsLauncherMix || isEmergencyStopped) {
      return;
    }
    if (launcherWriteTimer !== null) {
      clearTimeout(launcherWriteTimer);
      launcherWriteTimer = null;
    }

    launcherWritePending = true;
    try {
      await window.BallMachineBLE.setLauncherMix(
        Number(speedSlider.value),
        Number(spinSlider.value),
        Number(gainSlider.value)
      );
      controlTimeoutStatus.hidden = true;
    } catch (error) {
      reportCommandError("Failed to set Speed and Spin", error);
    } finally {
      launcherWritePending = false;
    }
  }

  function scheduleLauncherMix() {
    renderLauncherInputs();
    launcherWritePending = true;
    if (launcherWriteTimer !== null) {
      clearTimeout(launcherWriteTimer);
    }
    launcherWriteTimer = setTimeout(
      sendLauncherMix,
      LAUNCHER_WRITE_DEBOUNCE_MS
    );
  }

  motorCards.forEach(wireMotorCard);
  [speedSlider, spinSlider, gainSlider].forEach((slider) => {
    slider.addEventListener("input", scheduleLauncherMix);
    slider.addEventListener("change", sendLauncherMix);
  });
  spinPresetButtons.forEach((button) => {
    button.addEventListener("click", () => {
      spinSlider.value = button.dataset.spin;
      renderLauncherInputs();
      sendLauncherMix();
    });
  });
  launcherStopBtn.addEventListener("click", () => {
    speedSlider.value = 0;
    renderLauncherInputs();
    sendLauncherMix();
  });

  connectBtn.addEventListener("click", async () => {
    if (isConnected) {
      intentionalDisconnect = true;
      window.BallMachineBLE.disconnect();
      setConnectionUi("disconnected");
      return;
    }

    if (!window.BallMachineBLE.isSupported()) {
      setConnectionMessage(
        "Status: Web Bluetooth is not supported in this browser",
        true
      );
      return;
    }

    setConnectionUi("connecting");
    try {
      await window.BallMachineBLE.connect();
      intentionalDisconnect = false;
      setConnectionUi("connected");
    } catch (error) {
      console.error("Connection failed", error);
      setConnectionUi("disconnected");
      setConnectionMessage("Connection failed: " + error.message, true);
    }
  });

  estopBtn.addEventListener("click", async () => {
    try {
      await window.BallMachineBLE.emergencyStop();
      setEmergencyStopUi(true);
    } catch (error) {
      reportCommandError("Emergency stop failed", error);
    }
  });

  clearEstopBtn.addEventListener("click", async () => {
    try {
      await window.BallMachineBLE.clearEmergencyStop();
      setEmergencyStopUi(false);
    } catch (error) {
      reportCommandError("Clear emergency stop failed", error);
    }
  });

  window.BallMachineBLE.onStatus = applyStatus;
  window.BallMachineBLE.onDisconnected = () => {
    if (intentionalDisconnect) {
      intentionalDisconnect = false;
      return;
    }
    setConnectionUi("lost");
  };

  setConnectionUi("disconnected");

  if ("serviceWorker" in navigator) {
    window.addEventListener("load", () => {
      navigator.serviceWorker.register("service-worker.js").catch((error) => {
        console.warn("Service worker registration failed", error);
      });
    });
  }
})();
