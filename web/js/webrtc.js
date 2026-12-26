export function createWebRTCClient(videoElem, {
    wsUrl = `ws://${location.hostname}:25565`,
    iceServers = [{ urls: "stun:stun.l.google.com:19302" }],
    statsIntervalMs = 2000,
    onDataChannel = null
} = {}) {
    const pc = new RTCPeerConnection({ iceServers });
    const ws = new WebSocket(wsUrl);
    let dc = null;

    ws.onopen = () => console.log("WS: open");
    ws.onerror = (e) => console.error("WS: error", e);
    ws.onclose = () => console.log("WS: close");

    ws.onmessage = async (ev) => {
        console.log("WS: message", ev.data);
        const msg = JSON.parse(ev.data);

        if (msg.sdp) {
            console.log("Signaling: remote SDP", msg.type);
            await pc.setRemoteDescription(msg);

            if (msg.type === "offer") {
                const answer = await pc.createAnswer();
                await pc.setLocalDescription(answer);
                ws.send(JSON.stringify({
                    type: answer.type,
                    sdp: answer.sdp
                }));
                console.log("Signaling: sent answer");
            }
        } else if (msg.candidate) {
            console.log("Signaling: remote candidate", msg);
            try {
                await pc.addIceCandidate(msg);
                console.log("ICE: addIceCandidate OK");
            } catch (err) {
                console.error("ICE candidate error", err);
            }
        }
    };

    pc.onicecandidate = (ev) => {
        if (ev.candidate) {
            console.log("ICE local candidate", ev.candidate);
            ws.send(JSON.stringify(ev.candidate));
        } else {
            console.log("ICE gathering complete");
        }
    };

    pc.oniceconnectionstatechange = () => {
        console.log("ICE state:", pc.iceConnectionState);
    };

    pc.onconnectionstatechange = () => {
        console.log("PC state:", pc.connectionState);
    };

    pc.ondatachannel = (ev) => {
        console.log("DataChannel created from remote:", ev.channel.label);
        dc = ev.channel;

        dc.onopen = () => console.log("DC: open");
        dc.onmessage = (e) => console.log("DC: message:", e.data);
        dc.onclose = () => console.log("DC: close");
        dc.onerror = (e) => console.error("DC: error", e);

        if (onDataChannel) onDataChannel(dc);
    };

    pc.ontrack = (ev) => {
        console.log("TRACK:", ev.track.kind, ev.track, ev.streams);
        
        if (ev.track.kind === "audio") {
            const audio = new Audio();
            audio.srcObject = new MediaStream([ev.track]);
            audio.autoplay = true;
            audio.play().catch(() => {
                window.addEventListener("pointerdown", () => audio.play(), { once: true });
            });
            return;
        }

        const stream = ev.streams[0];
        if (!stream) {
            console.error("No stream received!");
            return;
        }

        
        videoElem.srcObject = stream;
        console.log("Attachedstream");

        videoElem.onloadedmetadata = async () => {
            console.log("Metadata loaded:", videoElem.videoWidth, "x", videoElem.videoHeight);
            try {
                await videoElem.play();
                console.log("video.play() succeeded");
            } catch (err) {
                console.error("video.play() failed", err);
            }
        };

        videoElem.onplaying = () => console.log("VIDEO PLAYING");
        videoElem.onpause = () => console.log("VIDEO PAUSED");
        videoElem.onerror = (e) => console.error("VIDEO ERROR", e);
    };

    const statsTimer = statsIntervalMs > 0 ? setInterval(async () => {
        console.log("----- VIDEO STATE -----", {
            readyState: videoElem.readyState,
            currentTime: videoElem.currentTime,
            paused: videoElem.paused,
            videoWidth: videoElem.videoWidth,
            videoHeight: videoElem.videoHeight
        });

        const stats = await pc.getStats();
        stats.forEach((report) => {
            if (report.type === "inbound-rtp" && report.kind === "video") {
                console.log("VIDEO RTP", {
                    framesReceived: report.framesReceived,
                    framesDecoded: report.framesDecoded,
                    framesDropped: report.framesDropped,
                    packetsReceived: report.packetsReceived,
                    keyFramesDecoded: report.keyFramesDecoded,
                    bytesReceived: report.bytesReceived
                });
            }
            if (report.type === "track") {
                console.log("TRACK STATS", {
                    framesReceived: report.framesReceived,
                    framesDecoded: report.framesDecoded,
                    framesDropped: report.framesDropped
                });
            }
        });
    }, statsIntervalMs) : null;

    function send(payload) {
        if (dc && dc.readyState === "open") {
            if (payload instanceof ArrayBuffer || ArrayBuffer.isView(payload)) {
                dc.send(payload);
            } else {
                dc.send(JSON.stringify(payload));
            }
        }
    }

    function close() {
        if (statsTimer) clearInterval(statsTimer);
        if (dc) dc.close();
        pc.close();
        ws.close();
    }

    return { pc, ws, send, close };
}
