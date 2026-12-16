const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");
const glyph = document.querySelectorAll(".glyph");
const weightEl = document.getElementById("weightValue");

let detector;
let isDetecting = false;

let slot1 = { pos: null, missed: 0 };
let slot2 = { pos: null, missed: 0 };
const MAX_MISSED_FRAMES = 25;

// Salva il carattere iniziale di ogni singolo .glyph dell'HTML
const ALPHABET = "abcdefghijklmnopqrstuvwxyz";
const DIGITS = "0123456789";
const initialChars = Array.from(glyph).map((el) => el.textContent.trim());
let stepOffset = 0;
let lastLetterStep = 0;
const LETTER_STEP_MS = 90;

function distance(a, b) {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

function map(value, a, b, c, d) {
  const t = Math.min(Math.max((value - a) / (b - a), 0), 1);
  return c + t * (d - c);
}

function drawFace(points, role) {
  ctx.fillStyle = role === 1 ? "red" : "orange";
  for (const p of points) {
    ctx.beginPath();
    ctx.arc(p.x, p.y, 2, 0, Math.PI * 2);
    ctx.fill();
  }

  // Riferimento rigido occhi (ciano)
  ctx.strokeStyle = "cyan";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[33].x, points[33].y);
  ctx.lineTo(points[263].x, points[263].y);
  ctx.stroke();

  // Linea apertura bocca (bianca): labbro sup 13 -> labbro inf 14
  ctx.strokeStyle = "white";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[13].x, points[13].y);
  ctx.lineTo(points[14].x, points[14].y);
  ctx.stroke();

  if (role === 1) {
    // VOLTO 1: arco SX (verde = Italic) e arco DX (giallo = Weight)
    ctx.strokeStyle = "lime";
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(points[159].x, points[159].y);
    ctx.lineTo(points[105].x, points[105].y);
    ctx.moveTo(points[33].x, points[33].y);
    ctx.lineTo(points[70].x, points[70].y);
    ctx.stroke();

    ctx.strokeStyle = "yellow";
    ctx.beginPath();
    ctx.moveTo(points[386].x, points[386].y);
    ctx.lineTo(points[334].x, points[334].y);
    ctx.moveTo(points[263].x, points[263].y);
    ctx.lineTo(points[300].x, points[300].y);
    ctx.stroke();
  } else {
    // VOLTO 2: punte interne SX e DX (magenta = Width)
    ctx.strokeStyle = "magenta";
    ctx.lineWidth = 3;
    ctx.beginPath();
    ctx.moveTo(points[133].x, points[133].y);
    ctx.lineTo(points[107].x, points[107].y);
    ctx.moveTo(points[362].x, points[362].y);
    ctx.lineTo(points[336].x, points[336].y);
    ctx.stroke();
  }
}

function assignFacesByArrival(detectedFaces) {
  let face1 = null;
  let face2 = null;

  if (detectedFaces.length === 0) {
    if (slot1.pos && ++slot1.missed > MAX_MISSED_FRAMES) slot1 = { pos: null, missed: 0 };
    if (slot2.pos && ++slot2.missed > MAX_MISSED_FRAMES) slot2 = { pos: null, missed: 0 };
    return [null, null];
  }

  if (detectedFaces.length === 1) {
    const f = detectedFaces[0];
    const nose = f.keypoints[1];

    if (slot1.pos && slot2.pos) {
      if (distance(nose, slot2.pos) < distance(nose, slot1.pos)) {
        face2 = f;
        slot2 = { pos: nose, missed: 0 };
        if (++slot1.missed > MAX_MISSED_FRAMES) slot1 = { pos: null, missed: 0 };
      } else {
        face1 = f;
        slot1 = { pos: nose, missed: 0 };
        if (++slot2.missed > MAX_MISSED_FRAMES) slot2 = { pos: null, missed: 0 };
      }
    } else if (!slot1.pos && slot2.pos) {
      if (distance(nose, slot2.pos) < canvas.width * 0.25) {
        face2 = f;
        slot2 = { pos: nose, missed: 0 };
      } else {
        face1 = f;
        slot1 = { pos: nose, missed: 0 };
        if (++slot2.missed > MAX_MISSED_FRAMES) slot2 = { pos: null, missed: 0 };
      }
    } else {
      face1 = f;
      slot1 = { pos: nose, missed: 0 };
      if (slot2.pos && ++slot2.missed > MAX_MISSED_FRAMES) slot2 = { pos: null, missed: 0 };
    }
    return [face1, face2];
  }

  const [fA, fB] = detectedFaces;
  const noseA = fA.keypoints[1];
  const noseB = fB.keypoints[1];

  if (slot1.pos && !slot2.pos) {
    if (distance(noseA, slot1.pos) <= distance(noseB, slot1.pos)) {
      face1 = fA;
      face2 = fB;
    } else {
      face1 = fB;
      face2 = fA;
    }
  } else if (!slot1.pos && slot2.pos) {
    if (distance(noseA, slot2.pos) <= distance(noseB, slot2.pos)) {
      face2 = fA;
      face1 = fB;
    } else {
      face2 = fB;
      face1 = fA;
    }
  } else if (slot1.pos && slot2.pos) {
    const keepDist = distance(noseA, slot1.pos) + distance(noseB, slot2.pos);
    const swapDist = distance(noseA, slot2.pos) + distance(noseB, slot1.pos);
    if (keepDist <= swapDist) {
      face1 = fA;
      face2 = fB;
    } else {
      face1 = fB;
      face2 = fA;
    }
  } else {
    face1 = fA;
    face2 = fB;
  }

  slot1 = { pos: face1.keypoints[1], missed: 0 };
  slot2 = { pos: face2.keypoints[1], missed: 0 };
  return [face1, face2];
}

async function detect() {
  if (!isDetecting && video.readyState >= 2 && video.videoWidth > 0) {
    isDetecting = true;
    try {
      const faces = await detector.estimateFaces(video, { flipHorizontal: false });

      ctx.clearRect(0, 0, canvas.width, canvas.height);

      const [face1, face2] = assignFacesByArrival(faces);

      let weight = 100;
      let italic = 0;
      let width = 62;
      let isScrolling = false;
      let isUppercase = false;
      let statusParts = [];

      // --- VOLTO 1 (primo entrato): PESO (DX) + ITALIC (SX) + SCORRIMENTO BOCCA ---
      if (face1) {
        const p1 = face1.keypoints;
        const eyeSpan1 = distance(p1[33], p1[263]);

        const sxCen = distance(p1[159], p1[105]) / eyeSpan1;
        const sxLat = distance(p1[33], p1[70]) / eyeSpan1;
        const sxOuter = (sxCen + sxLat) / 2;

        const dxCen = distance(p1[386], p1[334]) / eyeSpan1;
        const dxLat = distance(p1[263], p1[300]) / eyeSpan1;
        const dxOuter = (dxCen + dxLat) / 2;

        const sxSignal = sxOuter - dxOuter * 0.65;
        const dxSignal = dxOuter - sxOuter * 0.65;

        weight = map(dxSignal, 0.085, 0.105, 100, 900);
        italic = map(sxSignal, 0.085, 0.095, 0, 1);

        // Bocca Faccia 1: aperta -> scorre lettere e numeri
        const mouthOpen1 = distance(p1[13], p1[14]) / eyeSpan1;
        isScrolling = mouthOpen1 > 0.14;

        statusParts.push(
          `F1 -> W:${Math.round(weight)} (${dxSignal.toFixed(3)}) I:${italic.toFixed(2)} (${sxSignal.toFixed(3)}) M:${mouthOpen1.toFixed(2)}`,
        );
        drawFace(p1, 1);
      } else {
        statusParts.push("F1 -> no face");
      }

      // --- VOLTO 2 (secondo entrato): SOLO WIDTH + MAIUSCOLE/MINUSCOLE BOCCA ---
      if (face2) {
        const p2 = face2.keypoints;
        const eyeSpan2 = distance(p2[33], p2[263]);

        const sxInt = distance(p2[133], p2[107]) / eyeSpan2;
        const dxInt = distance(p2[362], p2[336]) / eyeSpan2;
        const bothLift = Math.min(sxInt, dxInt);

        width = map(bothLift, 0.190, 0.240, 62, 100);

        // Bocca Faccia 2: aperta -> maiuscolo, chiusa -> minuscolo
        const mouthOpen2 = distance(p2[13], p2[14]) / eyeSpan2;
        isUppercase = mouthOpen2 > 0.14;

        statusParts.push(
          `F2 -> Wd:${Math.round(width)} (${bothLift.toFixed(3)}) M:${mouthOpen2.toFixed(2)}`,
        );
        drawFace(p2, 2);
      } else {
        statusParts.push("F2 -> no face");
      }

      // Incrementa il contatore di scorrimento finché Faccia 1 ha la bocca aperta
      if (isScrolling) {
        const now = performance.now();
        if (now - lastLetterStep >= LETTER_STEP_MS) {
          stepOffset += 1;
          lastLetterStep = now;
        }
      }

      const settings = `"ital" ${italic.toFixed(2)}, "wdth" ${width.toFixed(1)}, "wght" ${Math.round(weight)}`;

      glyph.forEach((el, i) => {
        const orig = initialChars[i];
        const lowerOrig = orig.toLowerCase();
        const alphaIdx = ALPHABET.indexOf(lowerOrig);
        const digitIdx = DIGITS.indexOf(orig);

        if (alphaIdx !== -1) {
          // Lettera: avanza su a-z dal carattere iniziale
          const nextChar = ALPHABET[(alphaIdx + stepOffset) % ALPHABET.length];
          el.textContent = isUppercase ? nextChar.toUpperCase() : nextChar;
        } else if (digitIdx !== -1) {
          // Numero: avanza su 0-9 dal numero iniziale (7 -> 8 -> 9 -> 0...)
          el.textContent = DIGITS[(digitIdx + stepOffset) % DIGITS.length];
        } else {
          // Simboli come "/" restano invariati
          el.textContent = orig;
        }

        el.style.fontVariationSettings = settings;
      });

      if (weightEl) {
        weightEl.textContent = statusParts.join(" | ");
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
    if (weightEl) weightEl.textContent = "Loading model...";
    await tf.setBackend("webgl");
    await tf.ready();

    detector = await faceLandmarksDetection.createDetector(
      faceLandmarksDetection.SupportedModels.MediaPipeFaceMesh,
      {
        runtime: "mediapipe",
        solutionPath: "https://cdn.jsdelivr.net/npm/@mediapipe/face_mesh@0.4.1633559619",
        refineLandmarks: false,
        maxFaces: 2,
      },
    );

    video.srcObject = await navigator.mediaDevices.getUserMedia({ video: true });
    await video.play();
    canvas.width = video.videoWidth;
    canvas.height = video.videoHeight;
    detect();
  } catch (error) {
    if (weightEl) weightEl.textContent = "Error: " + error.message;
  }
}

start();
