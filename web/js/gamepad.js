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

function getButtonState(gamepad) {
    return gamepad.buttons.map((b) => b.pressed);
}

export function startGamepadPolling(send, { axisIntervalMs = 16, deadzone = 0.15 } = {}) {
    let gamepadIndex = null;
    let lastAxisSend = 0;
    let rafId = null;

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
                send({ type: "buttons", state: getButtonState(gamepad) });

                const now = performance.now();
                if (now - lastAxisSend > axisIntervalMs) {
                    lastAxisSend = now;
                    send({
                        type: "input",
                        lx: applyDeadzone(gamepad.axes[0], deadzone),
                        ly: applyDeadzone(gamepad.axes[1], deadzone),
                        rx: applyDeadzone(gamepad.axes[2], deadzone),
                        ry: applyDeadzone(gamepad.axes[3], deadzone),
                        lt: gamepad.buttons[6]?.value ?? 0,
                        rt: gamepad.buttons[7]?.value ?? 0
                    });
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
