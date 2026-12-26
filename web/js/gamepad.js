export const BUTTON_NAMES = [
    "A", "B", "X", "Y",
    "LB", "RB", "LT", "RT",
    "BACK", "START", "LS", "RS",
    "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT",
    "HOME"
];

function applyDeadzone(v, deadzone = 0.15) {
    return Math.abs(v) < deadzone ? 0 : v;
}

function getButtonMask(gamepad) {
    let mask = 0;
    const len = Math.min(gamepad.buttons.length, 32);
    for (let i = 0; i < len; i++) {
        if (gamepad.buttons[i].pressed) mask |= (1 << i);
    }
    return mask >>> 0;
}

export function startGamepadPolling(send, { axisIntervalMs = 16, keepAliveMs = 100, deadzone = 0.15 } = {}) {
    let gamepadIndex = null;
    let lastSend = 0;
    let lastButtons = 0;
    let lastAxes = [0, 0, 0, 0, 0, 0];
    let rafId = null;

    const packet = new ArrayBuffer(11);
    const view = new DataView(packet);
    view.setUint8(0, 1);

    function onConnected(e) {
        console.log("Gamepad connected:", e.gamepad.id);
        gamepadIndex = e.gamepad.index;
    }

    function onDisconnected(e) {
        console.log("Gamepad disconnected:", e.gamepad.id);
        if (gamepadIndex === e.gamepad.index) {
            gamepadIndex = null;
        }
    }

    function poll() {
        if (gamepadIndex !== null) {
            const gamepad = navigator.getGamepads()[gamepadIndex];
            if (gamepad) {
                const now = performance.now();
                const mask = getButtonMask(gamepad);
                const buttonsChanged = mask !== lastButtons;

                const lx = applyDeadzone(gamepad.axes[0], deadzone);
                const ly = applyDeadzone(gamepad.axes[1], deadzone);
                const rx = applyDeadzone(gamepad.axes[2], deadzone);
                const ry = applyDeadzone(gamepad.axes[3], deadzone);
                const lt = gamepad.buttons[6]?.value ?? 0;
                const rt = gamepad.buttons[7]?.value ?? 0;

                const axesChanged =
                    (now - lastSend >= axisIntervalMs) && (
                        Math.abs(lx - lastAxes[0]) > 0.005 ||
                        Math.abs(ly - lastAxes[1]) > 0.005 ||
                        Math.abs(rx - lastAxes[2]) > 0.005 ||
                        Math.abs(ry - lastAxes[3]) > 0.005 ||
                        Math.abs(lt - lastAxes[4]) > 0.005 ||
                        Math.abs(rt - lastAxes[5]) > 0.005
                    );

                // Send immediately on button change, throttled on axis change, or keepalive
                if (buttonsChanged || axesChanged || (now - lastSend >= keepAliveMs)) {
                    lastButtons = mask;
                    lastAxes[0] = lx; lastAxes[1] = ly;
                    lastAxes[2] = rx; lastAxes[3] = ry;
                    lastAxes[4] = lt; lastAxes[5] = rt;
                    lastSend = now;

                    view.setUint32(1, mask, true); // little-endian
                    view.setInt8(5, Math.max(-127, Math.min(127, Math.round(lx * 127))));
                    view.setInt8(6, Math.max(-127, Math.min(127, Math.round(ly * 127))));
                    view.setInt8(7, Math.max(-127, Math.min(127, Math.round(rx * 127))));
                    view.setInt8(8, Math.max(-127, Math.min(127, Math.round(ry * 127))));
                    view.setUint8(9, Math.max(0, Math.min(255, Math.round(lt * 255))));
                    view.setUint8(10, Math.max(0, Math.min(255, Math.round(rt * 255))));
                    send(packet);
                 }
            }
        }
        rafId = requestAnimationFrame(poll);
    }

    window.addEventListener("gamepadconnected", onConnected);
    window.addEventListener("gamepaddisconnected", onDisconnected);
    rafId = requestAnimationFrame(poll);

    return function stop() {
        if (rafId !== null) cancelAnimationFrame(rafId);
        window.removeEventListener("gamepadconnected", onConnected);
        window.removeEventListener("gamepaddisconnected", onDisconnected);
    };
}
