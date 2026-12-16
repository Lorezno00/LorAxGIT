const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");

const sheet = document.getElementById("sheet");
const wordEls = Array.from(document.querySelectorAll(".word"));
const statusEl = document.getElementById("statusValue");

let detector;
let isDetecting = false;

// Stato fisico delle 4 parole
const items = wordEls.map((el, i) => ({
  el,
  x: 0,
  y: 0,
  vx: 0,
  vy: 0,
  mass: 0.85 + i * 0.12,
}));

let tiltX = 0; // -1 (sinistra) ... +1 (destra)
let tiltY = 0; // -1 (alto)     ... +1 (basso)

function initPositions() {
  const sw = sheet.clientWidth;
  const sh = sheet.clientHeight;
  const stepY = sh / (items.length + 1);

  items.forEach((item, i) => {
    item.x = (sw - item.el.offsetWidth) / 2;
    item.y = stepY * (i + 1) - item.el.offsetHeight / 2;
    item.vx = 0;
    item.vy = 0;
    item.el.style.left = `${item.x}px`;
    item.el.style.top = `${item.y}px`;
  });
}

window.addEventListener("load", initPositions);
window.addEventListener("resize", initPositions);

// Legge l'inclinazione fisica del PC misurando la rotazione della linea degli occhi
// e la posizione verticale del naso (abbassi la testa -> le scritte salgono)
async function detectTilt() {
  if (!isDetecting && detector && video.readyState >= 2 && video.videoWidth > 0) {
    isDetecting = true;
    try {
      const faces = await detector.estimateFaces(video, { flipHorizontal: false });
      ctx.clearRect(0, 0, canvas.width, canvas.height);

      if (faces.length > 0) {
        const kp = faces[0].keypoints;
        // Angolo esterno occhio sinistro (33) e occhio destro (263)
        const leftEye = kp[33];
        const rightEye = kp[263];
        const nose = kp[1];

        // Disegna linea dell'orizzonte sulla webcam
        ctx.strokeStyle = "yellow";
        ctx.lineWidth = 3;
        ctx.beginPath();
        ctx.moveTo(leftEye.x, leftEye.y);
        ctx.lineTo(rightEye.x, rightEye.y);
        ctx.stroke();

        ctx.fillStyle = "cyan";
        [leftEye, rightEye, nose].forEach((p) => {
          ctx.beginPath();
          ctx.arc(p.x, p.y, 4, 0, Math.PI * 2);
          ctx.fill();
        });

        // Calcola l'angolo di inclinazione (in radianti) tra i due occhi
        const dx = rightEye.x - leftEye.x;
        const dy = rightEye.y - leftEye.y;
        const angle = Math.atan2(dy, dx); // 0 = schermo dritto

        // Sensibilità: ±25 gradi corrispondono al massimo scivolamento (±1.0)
        const rawTiltX = Math.max(-1, Math.min(1, angle / 0.42));

        // Abbassi la testa -> nose.y cresce -> rawTiltY negativo -> le scritte salgono
        const noseOffsetY = (0.5 - nose.y / video.videoHeight) * 2.2;
        const rawTiltY = Math.max(-1, Math.min(1, noseOffsetY));

        // Smussamento leggero per un movimento fluido
        tiltX += (rawTiltX - tiltX) * 0.25;
        tiltY += (rawTiltY - tiltY) * 0.2;

        statusEl.textContent = `Tilt X: ${tiltX.toFixed(2)} | Y: ${tiltY.toFixed(2)}`;
      } else {
        // Se non vede il volto rallenta dolcemente
        tiltX *= 0.9;
        tiltY *= 0.9;
        statusEl.textContent = "Inquadra il volto nella webcam";
      }
    } catch (err) {
      console.warn("Errore rilevamento:", err);
    } finally {
      isDetecting = false;
    }
  }
}

function updatePhysics() {
  detectTilt();

  const sw = sheet.clientWidth;
  const sh = sheet.clientHeight;

  const gravityStrength = 0.85;
  const friction = 0.93;
  const bounce = 0.35;

  for (const item of items) {
    const maxX = Math.max(0, sw - item.el.offsetWidth);
    const maxY = Math.max(0, sh - item.el.offsetHeight);

    item.vx += (tiltX * gravityStrength) / item.mass;
    item.vy += (tiltY * gravityStrength) / item.mass;

    item.vx *= friction;
    item.vy *= friction;

    item.x += item.vx;
    item.y += item.vy;

    if (item.x < 0) {
      item.x = 0;
      item.vx = -item.vx * bounce;
    } else if (item.x > maxX) {
      item.x = maxX;
      item.vx = -item.vx * bounce;
    }

    if (item.y < 0) {
      item.y = 0;
      item.vy = -item.vy * bounce;
    } else if (item.y > maxY) {
      item.y = maxY;
      item.vy = -item.vy * bounce;
    }

    item.el.style.left = `${item.x}px`;
    item.el.style.top = `${item.y}px`;
  }

  requestAnimationFrame(updatePhysics);
}

async function start() {
  try {
    statusEl.textContent = "Caricamento modello...";
    await tf.setBackend("webgl");
    await tf.ready();

    detector = await faceLandmarksDetection.createDetector(
      faceLandmarksDetection.SupportedModels.MediaPipeFaceMesh,
      {
        runtime: "mediapipe",
        solutionPath: "https://cdn.jsdelivr.net/npm/@mediapipe/face_mesh@0.4.1633559619",
        refineLandmarks: false,
      }
    );

    const stream = await navigator.mediaDevices.getUserMedia({ video: true });
    video.srcObject = stream;
    await video.play();
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;

    initPositions();
    updatePhysics();
  } catch (err) {
    statusEl.textContent = "Errore: " + err.message;
  }
}

start();