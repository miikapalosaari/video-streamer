import { createWebRTCClient } from "./webrtc.js";
import { startGamepadPolling } from "./gamepad.js";

const videoElem = document.getElementById("remoteVideo");
const client = createWebRTCClient(videoElem);
startGamepadPolling(client.send);
