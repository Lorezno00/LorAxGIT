const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");

const sheet = document.getElementById("sheet");
const gridBg = document.getElementById("gridBg");
const words = Array.from(document.querySelectorAll(".word"));
const weightEl = document.getElementById("weightValue");

const COLS = 4;
const ROWS = 8;

let detector;
let isDetecting = false;

// Genera le 32 celle della griglia 4x8
const cells = [];
for (let r = 0; r < ROWS; r++) {
  for (let c = 0; c < COLS; c++) {
    const cell = document.createElement("div");
    cell.className = "grid-cell";
    cell.dataset.col = c;
    cell.dataset.row = r;
    gridBg.appendChild(cell);
    cells.push(cell);
  }
}

// Cursore visivo sul foglio
const cursor = document.createElement("div");
cursor.className = "hand-cursor";
cursor.style.display = "none";
sheet.appendChild(cursor);

let grabbedWord = null;

function distance(a, b) {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

function placeWordsOnGrid() {
  const sw = sheet.clientWidth;
  const sh = sheet.clientHeight;
  const cellW = sw / COLS;
  const cellH = sh / ROWS;

  words.forEach((w) => {
    const col = parseInt(w.dataset.col, 10);
    const row = parseInt(w.dataset.row, 10);

    w.style.width = `${cellW}px`;
    w.style.height = `${cellH}px`;
    w.style.left = `${col * cellW}px`;
    w.style.top = `${row * cellH}px`;
  });
}

window.addEventListener("load", placeWordsOnGrid);
window.addEventListener("resize", placeWordsOnGrid);

function drawHand(points, isPinching) {
  ctx.fillStyle = "red";
  for (const p of points) {
    ctx.beginPath();
    ctx.arc(p.x, p.y, 2, 0, Math.PI * 2);
    ctx.fill();
  }

  ctx.strokeStyle = isPinching ? "lime" : "yellow";
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.moveTo(points[4].x, points[4].y);
  ctx.lineTo(points[8].x, points[8].y);
  ctx.stroke();

  const midX = (points[4].x + points[8].x) / 2;
  const midY = (points[4].y + points[8].y) / 2;
  ctx.fillStyle = isPinching ? "lime" : "cyan";
  ctx.beginPath();
  ctx.arc(midX, midY, 5, 0, Math.PI * 2);
  ctx.fill();
}

function getCellAt(x, y) {
  const sw = sheet.clientWidth;
  const sh = sheet.clientHeight;
  const col = Math.min(Math.max(Math.floor((x / sw) * COLS), 0), COLS - 1);
  const row = Math.min(Math.max(Math.floor((y / sh) * ROWS), 0), ROWS - 1);
  return { col, row };
}

// Cerca la parola nella cella puntata o entro una piccola tolleranza attorno al suo centro
function findWordAt(x, y) {
  const sw = sheet.clientWidth;
  const sh = sheet.clientHeight;
  const cellW = sw / COLS;
  const cellH = sh / ROWS;
  const { col, row } = getCellAt(x, y);

  // 1. Controllo diretto sulla cella
  for (const w of words) {
    if (parseInt(w.dataset.col, 10) === col && parseInt(w.dataset.row, 10) === row) {
      return w;
    }
  }

  // 2. Fallback con tolleranza (se il cursore è appena fuori dal bordo della cella)
  let closest = null;
  let minDist = Math.max(cellW, cellH) * 0.85;

  for (const w of words) {
    const wCol = parseInt(w.dataset.col, 10);
    const wRow = parseInt(w.dataset.row, 10);
    const cx = (wCol + 0.5) * cellW;
    const cy = (wRow + 0.5) * cellH;
    const d = Math.hypot(x - cx, y - cy);
    if (d < minDist) {
      minDist = d;
      closest = w;
    }
  }

  return closest;
}

function isCellOccupied(col, row, ignoreWord) {
  return words.some(
    (w) =>
      w !== ignoreWord &&
      parseInt(w.dataset.col, 10) === col &&
      parseInt(w.dataset.row, 10) === row
  );
}

async function detect() {
  if (!isDetecting && video.readyState >= 2 && video.videoWidth > 0) {
    isDetecting = true;
    try {
      if (canvas.width !== video.videoWidth || canvas.height !== video.videoHeight) {
        canvas.width = video.videoWidth;
        canvas.height = video.videoHeight;
      }

      const hands = await detector.estimateHands(video, { flipHorizontal: false });
      ctx.clearRect(0, 0, canvas.width, canvas.height);

      const sw = sheet.clientWidth;
      const sh = sheet.clientHeight;

      cells.forEach((c) => c.classList.remove("highlight"));

      const hand = hands[0];

      if (!hand) {
        cursor.style.display = "none";
        if (grabbedWord) {
          grabbedWord.classList.remove("grabbed");
          grabbedWord = null;
        }
        weightEl.textContent = "Mostra una mano";
      } else {
        const p = hand.keypoints;
        const scale = Math.max(distance(p[0], p[9]), 1);
        const pinchDist = distance(p[4], p[8]) / scale;

        // Soglie realistiche per il pizzico pollice-indice
        const isPinching = grabbedWord ? pinchDist < 0.52 : pinchDist < 0.42;

        drawHand(p, isPinching);

        const rawX = (p[4].x + p[8].x) / 2;
        const rawY = (p[4].y + p[8].y) / 2;

        // Usa videoWidth / videoHeight reali per allineare perfettamente cursore e griglia
        const sheetX = Math.min(Math.max((1 - rawX / video.videoWidth) * sw, 0), sw - 1);
        const sheetY = Math.min(Math.max((rawY / video.videoHeight) * sh, 0), sh - 1);

        cursor.style.display = "block";
        cursor.style.left = `${sheetX}px`;
        cursor.style.top = `${sheetY}px`;
        cursor.classList.toggle("pinching", isPinching);

        const { col, row } = getCellAt(sheetX, sheetY);
        const cellIndex = row * COLS + col;
        if (cells[cellIndex]) {
          cells[cellIndex].classList.add("highlight");
        }

        if (isPinching) {
          if (!grabbedWord) {
            const target = findWordAt(sheetX, sheetY);
            if (target) {
              grabbedWord = target;
              grabbedWord.classList.add("grabbed");
            }
          }

          if (grabbedWord) {
            if (!isCellOccupied(col, row, grabbedWord)) {
              grabbedWord.dataset.col = col;
              grabbedWord.dataset.row = row;
              placeWordsOnGrid();
            }
            weightEl.textContent = `Presa: "${grabbedWord.textContent}" -> (${col + 1},${row + 1})`;
          } else {
            weightEl.textContent = `Pinch (${pinchDist.toFixed(2)}) - punta una parola`;
          }
        } else {
          if (grabbedWord) {
            grabbedWord.classList.remove("grabbed");
            grabbedWord = null;
          }
          weightEl.textContent = `Aperta (${pinchDist.toFixed(2)}) - Cella (${col + 1},${row + 1})`;
        }
      }
    } catch (err) {
      console.warn("Errore frame:", err);
    } finally {
      isDetecting = false;
    }
  }

  requestAnimationFrame(detect);
}

async function start() {
  try {
    weightEl.textContent = "Loading model...";
    await tf.setBackend("webgl");
    await tf.ready();

    detector = await handPoseDetection.createDetector(
      handPoseDetection.SupportedModels.MediaPipeHands,
      {
        runtime: "mediapipe",
        solutionPath: "https://cdn.jsdelivr.net/npm/@mediapipe/hands@0.4.1675469240",
        modelType: "full",
        maxHands: 1,
      }
    );

    video.srcObject = await navigator.mediaDevices.getUserMedia({ video: true });
    await video.play();
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    placeWordsOnGrid();
    detect();
  } catch (error) {
    weightEl.textContent = "Error: " + error.message;
  }
}

start();