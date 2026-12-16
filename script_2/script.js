const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");
const glyph = document.querySelectorAll(".glyph");
const weightEl = document.getElementById("weightValue");

let detector;
let isDetecting = false;

function distance(a, b) {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

function map(value, a, b, c, d) {
  const t = Math.min(Math.max((value - a) / (b - a), 0), 1);
  return c + t * (d - c);
}

function drawHand(points) {
  ctx.fillStyle = "red";
  for (const p of points) {
    ctx.beginPath();
    ctx.arc(p.x, p.y, 2, 0, Math.PI * 2);
    ctx.fill();
  }

  // Riferimento rigido verticale mano: Polso (0) -> Base medio (9) (ciano = Scala)
  ctx.strokeStyle = "cyan";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[0].x, points[0].y);
  ctx.lineTo(points[9].x, points[9].y);
  ctx.stroke();

  // Larghezza palmo: Base indice (5) <-> Base mignolo (17) (arancione = Rotazione / Italic)
  ctx.strokeStyle = "orange";
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.moveTo(points[5].x, points[5].y);
  ctx.lineTo(points[17].x, points[17].y);
  ctx.stroke();

  // Pollice (4) <-> Indice (8) (giallo = Weight)
  ctx.strokeStyle = "yellow";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[4].x, points[4].y);
  ctx.lineTo(points[8].x, points[8].y);
  ctx.stroke();

  // Indice (8) <-> Medio (12) (magenta = Width)
  ctx.strokeStyle = "magenta";
  ctx.lineWidth = 3;
  ctx.beginPath();
  ctx.moveTo(points[8].x, points[8].y);
  ctx.lineTo(points[12].x, points[12].y);
  ctx.stroke();

  // Anulare (16) collegato a Pollice (4), Medio (12) e Mignolo (20) (verde)
  ctx.strokeStyle = "lime";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[4].x, points[4].y);
  ctx.lineTo(points[16].x, points[16].y);
  ctx.moveTo(points[12].x, points[12].y);
  ctx.lineTo(points[16].x, points[16].y);
  ctx.lineTo(points[20].x, points[20].y);
  ctx.stroke();
}

async function detect() {
  if (!isDetecting && video.readyState >= 2 && video.videoWidth > 0) {
    isDetecting = true;
    try {
      const hands = await detector.estimateHands(video, { flipHorizontal: false });

      ctx.clearRect(0, 0, canvas.width, canvas.height);

      let weight = 100;
      let width = 62;
      let italic = 0;

      if (hands.length > 0) {
        const p = hands[0].keypoints;
        const handScale = distance(p[0], p[9]);

        // Distanze dita per Weight e Width
        const distPolliceIndice = distance(p[4], p[8]) / handScale;
        const distIndiceMedio = distance(p[8], p[12]) / handScale;

        // Larghezza apparente del palmo (nocca indice [5] <-> nocca mignolo [17])
        // Più ruoti la mano di taglio verso la camera, più questo valore scende
        const palmTurn = distance(p[5], p[17]) / handScale;

        weight = map(distPolliceIndice, 0.25, 1.30, 100, 900);
        width = map(distIndiceMedio, 0.15, 0.70, 62, 100);

        // Mappatura invertita: palmTurn alto (palmo frontale) -> 0 | palmTurn basso (mano di taglio) -> 1
        italic = map(palmTurn, 0.70, 0.20, 0, 1);

        weightEl.textContent = `H1 -> W:${Math.round(weight)} (${distPolliceIndice.toFixed(2)}) Wd:${Math.round(width)} (${distIndiceMedio.toFixed(2)}) I:${italic.toFixed(2)} (turn:${palmTurn.toFixed(2)})`;
        drawHand(p);
      } else {
        weightEl.textContent = "H1 -> no hand";
      }

      const settings = `"ital" ${italic.toFixed(2)}, "wdth" ${width.toFixed(1)}, "wght" ${Math.round(weight)}`;

      glyph.forEach((el) => {
        el.style.fontVariationSettings = settings;
      });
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
    detect();
  } catch (error) {
    weightEl.textContent = "Error: " + error.message;
  }
}

start();