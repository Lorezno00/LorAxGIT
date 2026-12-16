const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");
const sheet = document.getElementById("sheet");
const columnsContainer = document.getElementById("columns");
const weightEl = document.getElementById("weightValue");

const ALPHABET = "abcdefghijklmnopqrstuvwxyz";
const NUM_COLS = 4;

// Indici MediaPipe Hands da sinistra a destra: [mignolo, anulare, medio, indice]
const FINGER_TIPS = [8, 12, 16, 20];
const FINGER_PIPS = [18, 14, 10, 6];

const colOffsets = [0, 0, 0, 0];
const colSpeeds = [0, 0, 0, 0];
let centerWeight = 100;

let isDetecting = false;
let tracks = [];
let colGlyphs = [];

function distance(a, b) {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

function map(value, a, b, c, d) {
  const t = Math.min(Math.max((value - a) / (b - a), 0), 1);
  return c + t * (d - c);
}

function buildColumns() {
  columnsContainer.innerHTML = "";
  tracks = [];
  colGlyphs = [];

  for (let c = 0; c < NUM_COLS; c++) {
    const col = document.createElement("div");
    col.className = "col";

    const track = document.createElement("div");
    track.className = "track";

    const glyphsInCol = [];
    for (let copy = 0; copy < 2; copy++) {
      for (let i = 0; i < ALPHABET.length; i++) {
        const el = document.createElement("div");
        el.className = "glyph";
        el.textContent = ALPHABET[(i + c * 4) % ALPHABET.length];
        track.appendChild(el);
        glyphsInCol.push(el);
      }
    }

    col.appendChild(track);
    columnsContainer.appendChild(col);
    tracks.push(track);
    colGlyphs.push(glyphsInCol);
  }
}

function drawHand(landmarks, color) {
  ctx.fillStyle = color;
  for (const p of landmarks) {
    ctx.beginPath();
    ctx.arc(p.x * canvas.width, p.y * canvas.height, 3, 0, Math.PI * 2);
    ctx.fill();
  }
}

function drawSegment(a, b, color, width = 3) {
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.beginPath();
  ctx.moveTo(a.x * canvas.width, a.y * canvas.height);
  ctx.lineTo(b.x * canvas.width, b.y * canvas.height);
  ctx.stroke();
}

function onResults(results) {
  ctx.clearRect(0, 0, canvas.width, canvas.height);

  for (let i = 0; i < NUM_COLS; i++) {
    colSpeeds[i] = 0;
  }

  let statusParts = [];

  if (results.multiHandLandmarks && results.multiHandedness) {
    results.multiHandLandmarks.forEach((landmarks, idx) => {
      const label = results.multiHandedness[idx].label;

      // MANO SINISTRA: solo scorrimento verticale delle 4 colonne (nessun uso del pollice)
      if (label === "Left") {
        drawHand(landmarks, "lime");

        for (let i = 0; i < NUM_COLS; i++) {
          const tip = landmarks[FINGER_TIPS[i]];
          const pip = landmarks[FINGER_PIPS[i]];

          ctx.fillStyle = "yellow";
          ctx.beginPath();
          ctx.arc(tip.x * canvas.width, tip.y * canvas.height, 5, 0, Math.PI * 2);
          ctx.fill();

          const diff = tip.y - pip.y;
          const deadzone = 0.02;

          if (Math.abs(diff) > deadzone) {
            colSpeeds[i] = map(Math.abs(diff), deadzone, 0.12, 0, 8) * Math.sign(diff);
          } else {
            colSpeeds[i] = 0;
          }
        }

        statusParts.push(`L -> Col: ${colSpeeds.map((s) => s.toFixed(1)).join(", ")}`);
      }

      // MANO DESTRA: solo distanza tra pollice (4) e indice (8) per il peso (wght)
      if (label === "Right") {
        drawHand(landmarks, "cyan");

        const thumbR = landmarks[4];
        const indexR = landmarks[8];
        const pinchDist = distance(thumbR, indexR);
        drawSegment(thumbR, indexR, "magenta", 3);

        centerWeight = map(pinchDist, 0.04, 0.22, 100, 900);
        statusParts.push(`R -> W:${Math.round(centerWeight)} (${pinchDist.toFixed(3)})`);
      }
    });
  }

  if (weightEl) {
    weightEl.textContent = statusParts.length ? statusParts.join(" | ") : "No hands";
  }
}

function animate() {
  const sheetRect = sheet.getBoundingClientRect();
  const centerY = sheetRect.top + sheetRect.height / 2;

  for (let c = 0; c < NUM_COLS; c++) {
    const track = tracks[c];
    const halfHeight = track.scrollHeight / 2;

    if (halfHeight > 0) {
      colOffsets[c] = (colOffsets[c] + colSpeeds[c]) % halfHeight;
      if (colOffsets[c] > 0) colOffsets[c] -= halfHeight;
      track.style.transform = `translateY(${colOffsets[c]}px)`;
    }

    const glyphs = colGlyphs[c];
    let closestIdx = -1;
    let minDist = Infinity;

    for (let i = 0; i < glyphs.length; i++) {
      const rect = glyphs[i].getBoundingClientRect();
      const glyphCenterY = rect.top + rect.height / 2;
      const dist = Math.abs(glyphCenterY - centerY);
      if (dist < minDist) {
        minDist = dist;
        closestIdx = i;
      }
    }

    const activeSettings = `"wght" ${Math.round(centerWeight)}`;
    const defaultSettings = `"wght" 100`;

    for (let i = 0; i < glyphs.length; i++) {
      glyphs[i].style.fontVariationSettings = i === closestIdx ? activeSettings : defaultSettings;
    }
  }

  requestAnimationFrame(animate);
}

async function start() {
  buildColumns();
  animate();

  const hands = new Hands({
    locateFile: (file) => `https://cdn.jsdelivr.net/npm/@mediapipe/hands/${file}`,
  });

  hands.setOptions({
    maxNumHands: 2,
    modelComplexity: 1,
    minDetectionConfidence: 0.6,
    minTrackingConfidence: 0.6,
  });

  hands.onResults(onResults);

  try {
    const stream = await navigator.mediaDevices.getUserMedia({ video: true });
    video.srcObject = stream;
    await video.play();
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;

    async function detectLoop() {
      if (!isDetecting && video.readyState >= 2) {
        isDetecting = true;
        try {
          await hands.send({ image: video });
        } finally {
          isDetecting = false;
        }
      }
      requestAnimationFrame(detectLoop);
    }
    detectLoop();
  } catch (err) {
    if (weightEl) weightEl.textContent = "Error: " + err.message;
  }
}

start();
