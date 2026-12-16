const video = document.getElementById("webcam");
const canvas = document.getElementById("overlay");
const ctx = canvas.getContext("2d");
const glyph = document.querySelectorAll(".glyph");
const grid = document.querySelector(".grid");
const sheet = document.getElementById("sheet");
const weightEl = document.getElementById("weightValue");

let detector;
let isDetecting = false;

let lastWeight = 100;
let lastWidth = 62;

// Stato per inversione colori (mignolo + pollice)
let isInverted = false;
let pinkyWasTouching = false;

// Separa ogni parola in singoli span per centrarla e calcolare lo spazio esatto
glyph.forEach((el) => {
  const chars = el.textContent.trim().split("");
  if (chars.length > 0) {
    el.innerHTML = chars.map((ch) => `<span>${ch}</span>`).join("");
  }
});

function distance(a, b) {
  return Math.hypot(a.x - b.x, a.y - b.y);
}

function map(value, a, b, c, d) {
  const t = Math.min(Math.max((value - a) / (b - a), 0), 1);
  return c + t * (d - c);
}

function drawHand(points, role) {
  ctx.fillStyle = role === 1 ? "red" : "orange";
  for (const p of points) {
    ctx.beginPath();
    ctx.arc(p.x, p.y, 2, 0, Math.PI * 2);
    ctx.fill();
  }

  // Riferimento rigido verticale mano: Polso (0) -> Base medio (9) (ciano)
  ctx.strokeStyle = "cyan";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(points[0].x, points[0].y);
  ctx.lineTo(points[9].x, points[9].y);
  ctx.stroke();

  if (role === 1) {
    // MANO 1: Weight (giallo), Width (magenta), Inversione Pollice-Mignolo (blu)
    ctx.strokeStyle = "yellow";
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(points[4].x, points[4].y);
    ctx.lineTo(points[8].x, points[8].y);
    ctx.stroke();

    ctx.strokeStyle = "magenta";
    ctx.lineWidth = 3;
    ctx.beginPath();
    ctx.moveTo(points[8].x, points[8].y);
    ctx.lineTo(points[12].x, points[12].y);
    ctx.stroke();

    ctx.strokeStyle = "deepskyblue";
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(points[4].x, points[4].y);
    ctx.lineTo(points[20].x, points[20].y);
    ctx.stroke();
  } else {
    // MANO 2: Pizzico Pollice (4) <-> Indice (8) per Interlinea (verde)
    ctx.strokeStyle = "lime";
    ctx.lineWidth = 3;
    ctx.beginPath();
    ctx.moveTo(points[4].x, points[4].y);
    ctx.lineTo(points[8].x, points[8].y);
    ctx.stroke();
  }
}

async function detect() {
  if (!isDetecting && video.readyState >= 2 && video.videoWidth > 0) {
    isDetecting = true;
    try {
      const hands = await detector.estimateHands(video, { flipHorizontal: false });

      ctx.clearRect(0, 0, canvas.width, canvas.height);

      let weight = lastWeight;
      let width = lastWidth;
      let leading = 1.0;
      let gridPaddingY = 0;
      let spacingFactor = 0; // 0 = normale, <0 = stretto, >0 = largo fino al bordo
      let statusParts = [];

      let hand1 = null; // Controlla Weight, Width e Inversione
      let hand2 = null; // Controlla Interlinea (pizzico)

      for (const h of hands) {
        if (h.handedness === "Left" && !hand1) {
          hand1 = h;
        } else if (h.handedness === "Right" && !hand2) {
          hand2 = h;
        } else if (!hand1) {
          hand1 = h;
        } else if (!hand2) {
          hand2 = h;
        }
      }

      // --- MANO 1: WEIGHT + WIDTH + INVERSIONE (POLLICE + MIGNOLO) ---
      if (hand1) {
        const p1 = hand1.keypoints;
        const scale1 = distance(p1[0], p1[9]);

        const distPolliceIndice = distance(p1[4], p1[8]) / scale1;
        const distPolliceMedio = distance(p1[4], p1[12]) / scale1;
        const distPolliceMignolo = distance(p1[4], p1[20]) / scale1;
        const distIndiceMedio = distance(p1[8], p1[12]) / scale1;

        // Tocco tra mignolo (20) e pollice (4) -> inverte i colori senza transizione
        const pinkyTouchingNow = distPolliceMignolo < 0.25;
        if (pinkyTouchingNow && !pinkyWasTouching) {
          isInverted = !isInverted;
        }
        pinkyWasTouching = pinkyTouchingNow;

        // Blocca il peso se medio+pollice o mignolo+pollice sono uniti
        const lockWeight = distPolliceMedio < 0.32 || pinkyTouchingNow;

        if (!lockWeight) {
          weight = map(distPolliceIndice, 0.25, 1.30, 100, 900);
          lastWeight = weight;
        }

        width = map(distIndiceMedio, 0.15, 0.70, 62, 100);
        lastWidth = width;

        statusParts.push(
          `M1 -> W:${Math.round(weight)} Wd:${Math.round(width)}${isInverted ? " [INV]" : ""}`
        );
        drawHand(p1, 1);
      } else {
        pinkyWasTouching = false;
        statusParts.push("M1 -> no hand");
      }

      // --- MANO 2: SOLO INTERLINEA (PIZZICO POLLICE-INDICE) ---
      if (hand2) {
        const p2 = hand2.keypoints;
        const scale2 = distance(p2[0], p2[9]);

        const pinchLeading = distance(p2[4], p2[8]) / scale2;

        leading = map(pinchLeading, 0.20, 1.25, 0.6, 1.6);
        gridPaddingY = map(pinchLeading, 0.20, 1.25, 32, 0);

        statusParts.push(`M2 -> Lead:${leading.toFixed(2)}`);
        drawHand(p2, 2);
      } else {
        statusParts.push("M2 -> no hand");
      }

      // --- DISTANZA TRA LE DUE MANI: SPACING LIMITATO AI BORDI DEL FOGLIO ---
      if (hand1 && hand2) {
        const center1 = hand1.keypoints[9];
        const center2 = hand2.keypoints[9];
        const handsDist = distance(center1, center2) / canvas.width;

        // Fattore da -0.15 (compatto) a 1.0 (massima larghezza disponibile nel foglio)
        spacingFactor = map(handsDist, 0.15, 0.62, -0.15, 1.0);

        ctx.strokeStyle = "white";
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(center1.x, center1.y);
        ctx.lineTo(center2.x, center2.y);
        ctx.stroke();

        statusParts.push(`Sp:${Math.round(spacingFactor * 100)}%`);
      }

      if (sheet) {
        sheet.style.transition = "none";
        sheet.style.backgroundColor = isInverted ? "#ffffff" : "#000000";
      }

      const settings = `"ital" 0, "wdth" ${width.toFixed(1)}, "wght" ${Math.round(weight)}`;

      if (grid) {
        grid.style.paddingTop = `${gridPaddingY}%`;
        grid.style.paddingBottom = `${gridPaddingY}%`;
      }

      glyph.forEach((el) => {
        el.style.transition = "none";
        el.style.color = isInverted ? "#000000" : "#ffffff";
        el.style.fontVariationSettings = settings;
        el.style.lineHeight = leading.toFixed(2);
        el.style.letterSpacing = "0px";
        el.style.paddingLeft = "0px";

        // Calcola lo spazio massimo disponibile per questa specifica parola senza farla uscire
        const spans = el.querySelectorAll("span");
        if (spans.length > 1) {
          let totalCharsWidth = 0;
          spans.forEach((s) => (totalCharsWidth += s.offsetWidth));

          const availableWidth = el.clientWidth; // Larghezza interna già al netto del padding di 24px
          const maxTotalGap = Math.max(0, availableWidth - totalCharsWidth);
          const maxGapPerChar = maxTotalGap / (spans.length - 1);

          let finalGap = 0;
          if (spacingFactor >= 0) {
            finalGap = spacingFactor * maxGapPerChar;
          } else {
            // Quando avvicini le mani sotto la soglia, compatta leggermente le lettere senza sovrapporle troppo
            finalGap = spacingFactor * 64;
          }

          el.style.gap = `${finalGap.toFixed(1)}px`;
        }
      });

      weightEl.textContent = statusParts.join(" | ");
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
        maxHands: 2,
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