(() => {
  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
  const easeOut = "cubic-bezier(0.16, 1, 0.3, 1)";
  const easeIn = "cubic-bezier(0.45, 0, 0.8, 0.45)";
  const corners = [[-1, -1], [1, -1], [1, 1], [-1, 1]];
  const haloCurves = {
    sharp: { label: "Sharp" },
    smooth: { label: "Smooth", easing: "ease-in-out" },
    linear: { label: "Linear", easing: "linear" },
    accelerate: { label: "Ease in", easing: "ease-in" },
    decelerate: { label: "Ease out", easing: easeOut }
  };

  function layer(decoration, name, style = {}) {
    const element = document.createElement("span");
    element.className = `motion-${name}`;
    Object.assign(element.style, style);
    decoration.append(element);
    return element;
  }

  function transformTrack(element, points, transform) {
    const frames = points.map(([offset, value, easing = "ease-in-out"]) => ({
      offset, transform: transform(value), easing
    }));
    return [{ element, frames }];
  }

  function vibrate({ travel, beats }, { target }) {
    const peaks = 2 * beats;
    const points = Array.from({ length: peaks }, (_, index) => [
      (index + 0.5) / peaks,
      (index % 2 ? 1 : -1) * travel * (1 - index / peaks) ** 1.25
    ]);
    return transformTrack(target, [[0, 0], ...points, [1, 0]], x => `translateX(${x}px)`);
  }

  function rock({ angle, damping }, { target }) {
    const bounce = 1 - damping / 100;
    return transformTrack(target, [
      [0, 0, easeOut], [0.18, -angle], [0.4, angle * bounce],
      [0.64, -angle * bounce ** 2], [0.82, angle * bounce ** 3], [1, 0]
    ], degrees => `rotate(${degrees}deg)`);
  }

  function spring({ height, rebound }, { target }) {
    return transformTrack(target, [
      [0, 0, easeOut], [0.23, -height, easeIn], [0.48, height * 0.25, easeOut],
      [0.68, -height * rebound / 100], [1, 0]
    ], y => `translateY(${y}px)`);
  }

  function squeeze({ compression, rebound }, { surface }) {
    const amount = compression / 100;
    return transformTrack(surface, [
      [0, 0, easeOut], [0.21, amount, easeOut], [0.51, -amount * rebound / 100],
      [0.73, amount * 0.2], [1, 0]
    ], shift => `scale(${1 + 0.65 * shift}, ${1 - shift})`);
  }

  function echo({ reach, waves }, { decoration }) {
    return Array.from({ length: waves }, (_, index) => {
      const start = 0.03 + index * 0.16;
      const peak = start + 0.19;
      return {
        element: layer(decoration, "wave"),
        frames: [
          { offset: 0, opacity: 0, inset: "-1px" },
          { offset: start, opacity: 0, inset: "-1px" },
          { offset: peak, opacity: 0.72 - index * 0.12, inset: `${-reach * 0.42}px`, easing: easeOut },
          { offset: 1, opacity: 0, inset: `${-reach}px` }
        ]
      };
    });
  }

  function sweep({ width, brightness }, { decoration }) {
    const track = layer(decoration, "gleam-track");
    const gleam = layer(track, "gleam", { inlineSize: `${width}%` });
    return [{
      element: gleam,
      frames: [
        { offset: 0, left: "-5%", opacity: 0 },
        { offset: 0.17, left: "13%", opacity: brightness / 100 },
        { offset: 0.83, left: "87%", opacity: brightness / 100 },
        { offset: 1, left: "105%", opacity: 0 }
      ]
    }];
  }

  function markCorners({ travel, length }, { decoration }) {
    return corners.map(([x, y]) => ({
      element: layer(decoration, "corner", { inlineSize: `${length}px`, blockSize: `${length}px` }),
      frames: [
        { offset: 0, translate: `${x * travel}px ${y * travel}px`, opacity: 0, easing: easeOut },
        { offset: 0.28, translate: `${x * 3}px ${y * 3}px`, opacity: 1 },
        { offset: 0.53, translate: `${x * 2}px ${y * 2}px`, opacity: 0.85, easing: easeOut },
        { offset: 1, translate: `${-x * 2}px ${-y * 2}px`, opacity: 0 }
      ]
    }));
  }

  function sideLines({ travel, length }, { decoration }) {
    return [-1, 1].map(x => ({
      element: layer(decoration, "line", { blockSize: `${length}px` }),
      frames: [
        { offset: 0, translate: "0px", opacity: 0 },
        { offset: 0.18, translate: `${x * travel * 0.35}px`, opacity: 0.95 },
        { offset: 0.32, translate: `${x * travel * 0.8}px`, opacity: 0.65 },
        { offset: 0.48, translate: `${x * travel}px`, opacity: 0 },
        { offset: 0.51, translate: "0px", opacity: 0 },
        { offset: 0.67, translate: `${x * travel * 0.3}px`, opacity: 0.58, easing: easeOut },
        { offset: 1, translate: `${x * travel * 0.8}px`, opacity: 0 }
      ]
    }));
  }

  function halo({ radius, brightness, appear, fade }, { decoration }) {
    const glow = layer(decoration, "halo");
    glow.style.setProperty("--halo-radius", `${radius}px`);
    return [{
      element: glow,
      frames: [
        { offset: 0, opacity: 0, scale: 0.98, easing: haloCurves[appear].easing ?? "step-start" },
        { offset: 0.32, opacity: brightness / 100, scale: 1.01, easing: haloCurves[fade].easing ?? "step-end" },
        { offset: 1, opacity: 0, scale: 1.035 }
      ]
    }];
  }

  function scatter({ reach, sparks }, { decoration }) {
    return Array.from({ length: sparks }, (_, index) => {
      const [x, y] = corners[index % corners.length];
      const tier = Math.floor(index / corners.length);
      const start = tier * 0.09;
      const endX = x * reach * [0.86, 1, 0.43][tier];
      const endY = y * reach * [0.86, 0.43, 1][tier];
      const element = layer(decoration, "spark", {
        left: x < 0 ? "3px" : "calc(100% - 8px)",
        top: y < 0 ? "3px" : "calc(100% - 8px)"
      });
      return {
        element,
        frames: [
          { offset: 0, transform: "translate(0px, 0px) rotate(45deg) scale(0.6)", opacity: 0 },
          { offset: start + 0.07, transform: "translate(0px, 0px) rotate(45deg) scale(0.6)", opacity: 0 },
          { offset: start + 0.24, transform: `translate(${endX * 0.53}px, ${endY * 0.53}px) rotate(45deg) scale(1)`, opacity: 0.95, easing: easeOut },
          { offset: start + 0.43, transform: `translate(${endX * 0.82}px, ${endY * 0.82}px) rotate(67deg) scale(0.8)`, opacity: 0.65 },
          { offset: 1, transform: `translate(${endX}px, ${endY}px) rotate(100deg) scale(0.35)`, opacity: 0 }
        ]
      };
    });
  }

  function range(key, label, unit, min, max, initial, step = 1) {
    return { key, label, unit, min, max, step, initial };
  }

  function curve(key, label, initial) {
    return { key, label, initial, options: haloCurves };
  }

  function variant(name, description, duration, pause, controls, tracks) {
    const parameters = [
      range("duration", "Pulse duration", "ms", 180, 1500, duration, 20),
      range("pause", "Delay between pulses", "ms", 300, 2400, pause, 20),
      ...controls
    ];
    return { name, description, parameters, tracks };
  }

  const variants = [
    variant("Microshake", "Short, damped side-to-side motion.", 320, 1000, [
      range("travel", "Side-to-side travel", "px", 1, 8, 4, 0.5),
      range("beats", "Oscillation count", "", 1, 5, 3)
    ], vibrate),
    variant("Sway", "The card gently rocks around a point near the top.", 500, 1000, [
      range("angle", "Tilt angle", "°", 0.2, 2.5, 1.3, 0.1),
      range("damping", "Damping", "%", 15, 85, 45, 5)
    ], rock),
    variant("Spring bounce", "The card rises and settles softly.", 520, 1000, [
      range("height", "Bounce height", "px", 2, 14, 9),
      range("rebound", "Secondary rebound", "%", 0, 80, 40, 5)
    ], spring),
    variant("Squash and recoil", "Brief vertical compression with a springy return.", 460, 1040, [
      range("compression", "Vertical compression", "%", 1, 6, 3.5, 0.5),
      range("rebound", "Recoil strength", "%", 0, 100, 70, 5)
    ], squeeze),
    variant("Sound echo", "Rounded waves radiate from the outline and fade.", 820, 680, [
      range("reach", "Wave reach", "px", 4, 20, 16),
      range("waves", "Wave count", "", 1, 3, 2)
    ], echo),
    variant("Edge highlight", "A soft highlight moves left to right across the upper border.", 800, 660, [
      range("width", "Highlight length", "%", 12, 70, 40),
      range("brightness", "Highlight brightness", "%", 20, 100, 90, 5)
    ], sweep),
    variant("Corner pulse", "Four corner markers move toward the outline and fade.", 640, 820, [
      range("travel", "Marker travel", "px", 4, 16, 12),
      range("length", "Marker length", "px", 8, 32, 22)
    ], markCorners),
    variant("Vibration lines", "Short side arcs suggest a ringing alert.", 660, 860, [
      range("travel", "Arc travel", "px", 2, 9, 7),
      range("length", "Arc length", "px", 14, 62, 38)
    ], sideLines),
    variant("Halo", "A glow around the card with separate fade-in and fade-out curves.", 1060, 760, [
      range("radius", "Glow radius", "px", 8, 28, 20),
      range("brightness", "Glow brightness", "%", 15, 85, 55, 5),
      curve("appear", "Fade-in", "decelerate"),
      curve("fade", "Fade-out", "smooth")
    ], halo),
    variant("Sparks", "Small particles spread from the corners in a short wave.", 720, 1000, [
      range("reach", "Particle reach", "px", 6, 22, 18),
      range("sparks", "Spark count", "", 4, 12, 8, 4)
    ], scatter)
  ];

  const formatValue = new Intl.NumberFormat("en");

  function updateReadout(input, readout, value, unit) {
    const separator = unit && unit !== "°" ? "\u00a0" : "";
    readout.value = `${formatValue.format(value)}${separator}${unit}`;
    input.setAttribute("aria-valuetext", readout.value);
  }

  function createMotionPreview({ scope, prefix, target, surface, decoration, pulseCard, initial = 0 }) {
    const selector = scope.querySelector(`#${prefix}-variant`);
    const description = scope.querySelector(`#${prefix}-description`);
    const sliders = scope.querySelector(".motion-sliders");
    const baseline = scope.querySelector(`#${prefix}-baseline`);
    const repetition = scope.querySelector(`#${prefix}-repeat`);
    const reset = scope.querySelector(`#${prefix}-reset`);
    const pulseDuration = pulseCard
      ? parseFloat(getComputedStyle(pulseCard).getPropertyValue("--motion-signal-pulse-ms"))
      : 0;
    const effects = variants.map(effect => ({
      ...effect,
      values: Object.fromEntries(effect.parameters.map(({ key, initial }) => [key, initial]))
    }));
    let active = effects[initial];
    let playing = false;
    let animations = [];
    let cycle = 0;
    let finishTimer;

    function clearMotion() {
      clearTimeout(finishTimer);
      animations.forEach(animation => animation.cancel());
      animations = [];
      decoration.replaceChildren();
    }

    function stop() {
      playing = false;
      clearMotion();
      pulseCard?.classList.remove("is-pulsing");
    }

    function refreshMotion(keepPhase = false) {
      const loop = repetition.value === "loop";
      const elapsed = animations[0]?.currentTime ?? 0;
      const phase = keepPhase && loop && cycle ? (elapsed % cycle) / cycle : 0;
      clearMotion();
      if (!playing || !active) return;

      const { duration, pause } = active.values;
      cycle = loop ? duration + pause : Math.max(duration, pulseDuration);
      if (!baseline?.checked) {
        animations = active.tracks(active.values, { target, surface, decoration }).map(({ element, frames }) => {
          const keyframes = frames.map(frame => ({ ...frame, offset: frame.offset * duration / cycle }));
          if (duration < cycle) keyframes.push({ ...keyframes[keyframes.length - 1], offset: 1 });
          const animation = element.animate(keyframes, { duration: cycle, iterations: loop ? Infinity : 1 });
          animation.currentTime = phase * cycle;
          return animation;
        });
      }

      if (!loop) finishTimer = setTimeout(stop, baseline?.checked ? pulseDuration : cycle);
    }

    function play() {
      stop();
      playing = true;
      if (pulseCard) {
        pulseCard.style.setProperty("--signal-pulse-cycles", repetition.value === "loop" ? "infinite" : "1");
        void pulseCard.offsetWidth;
        pulseCard.classList.add("is-pulsing");
      }
      refreshMotion();
    }

    function updateParameter(key, value) {
      active.values[key] = value;
      if (playing && repetition.value === "once") play();
      else refreshMotion(true);
    }

    function renderParameter({ key, label, unit, min, max, step, options }) {
      const id = `${prefix}-${key}`;
      if (options) {
        const setting = document.createElement("label");
        setting.className = "pulse-cycles";
        setting.htmlFor = id;
        const select = document.createElement("select");
        select.id = id;
        for (const [value, { label }] of Object.entries(options)) select.add(new Option(label, value));
        select.value = active.values[key];
        select.addEventListener("change", () => updateParameter(key, select.value));
        setting.append(label, select);
        return setting;
      }

      const setting = document.createElement("div");
      setting.className = "pulse-setting";
      const input = document.createElement("input");
      Object.assign(input, { id, type: "range", min, max, step, value: active.values[key] });
      input.disabled = key === "pause" && repetition.value === "once";
      const caption = document.createElement("label");
      caption.htmlFor = input.id;
      caption.textContent = label;
      const readout = document.createElement("output");
      readout.setAttribute("for", input.id);
      readout.setAttribute("aria-hidden", "true");
      updateReadout(input, readout, input.valueAsNumber, unit);
      input.addEventListener("input", () => {
        updateReadout(input, readout, input.valueAsNumber, unit);
        updateParameter(key, input.valueAsNumber);
      });
      setting.append(caption, readout, input);
      return setting;
    }

    function renderControls() {
      if (description) description.textContent = active?.description ?? "";
      reset.disabled = !active;
      sliders.replaceChildren(...(active?.parameters ?? []).map(renderParameter));
    }

    effects.forEach((effect, index) => selector.add(new Option(effect.name, index)));
    if (!pulseCard) selector.add(new Option("No animation", "off"));
    selector.value = initial;
    selector.addEventListener("change", () => {
      active = effects[selector.value];
      renderControls();
      if (playing) play();
    });

    baseline?.addEventListener("change", () => {
      if (!playing) return;
      if (repetition.value === "loop") refreshMotion();
      else play();
    });
    repetition.addEventListener("change", () => {
      const pause = sliders.querySelector(`#${prefix}-pause`);
      if (pause) pause.disabled = repetition.value === "once";
      if (playing) play();
    });
    reducedMotion.addEventListener("change", event => { if (event.matches) stop(); });
    reset.addEventListener("click", () => {
      for (const { key, unit, initial, options } of active.parameters) {
        active.values[key] = initial;
        const input = sliders.querySelector(`#${prefix}-${key}`);
        input.value = initial;
        if (!options) updateReadout(input, input.previousElementSibling, initial, unit);
      }
      if (playing) play();
    });

    renderControls();
    return { play, stop };
  }

  const sample = document.querySelector("#signal-motion");
  const card = sample.querySelector("#motion-card");
  const original = createMotionPreview({
    scope: sample,
    prefix: "motion",
    target: sample.querySelector(".motion-target"),
    surface: card,
    decoration: sample.querySelector(".motion-decoration"),
    pulseCard: card
  });
  sample.querySelector("#motion-play").addEventListener("click", original.play);
  sample.querySelector("#motion-stop").addEventListener("click", original.stop);
  sample.querySelector("#motion-dismiss").addEventListener("click", original.stop);

  const completion = document.querySelector("#signal-completion");
  const stage = completion.querySelector(".completion-target");
  const completionCard = completion.querySelector("#completion-card");
  const confirm = completion.querySelector("#completion-confirm");
  const buttonAttention = confirm.querySelector(".completion-attention");
  const buttonLabel = confirm.querySelector(".completion-button-label");
  const color = completion.querySelector("#completion-color");
  const playButton = completion.querySelector("#completion-play");
  const status = completion.querySelector("#completion-status");
  const cardMotion = createMotionPreview({
    scope: completion.querySelector("#completion-card-controls"),
    prefix: "completion-card",
    target: stage,
    surface: completionCard,
    decoration: stage.querySelector(".completion-card-decoration")
  });
  const buttonMotion = createMotionPreview({
    scope: completion.querySelector("#completion-button-controls"),
    prefix: "completion-button",
    target: buttonAttention,
    surface: buttonAttention,
    decoration: buttonAttention.querySelector(".motion-decoration"),
    initial: 8
  });

  function stopCompletionMotion() {
    cardMotion.stop();
    buttonMotion.stop();
  }

  function updateColor() {
    confirm.dataset.color = color.value;
  }

  color.addEventListener("change", updateColor);
  updateColor();
  playButton.addEventListener("click", () => {
    stage.classList.remove("is-confirming", "is-confirmed");
    confirm.removeAttribute("aria-disabled");
    buttonLabel.textContent = "Done";
    status.textContent = "";
    cardMotion.play();
    buttonMotion.play();
  });
  completion.querySelector("#completion-stop").addEventListener("click", stopCompletionMotion);
  confirm.addEventListener("click", () => {
    if (confirm.getAttribute("aria-disabled") === "true") return;
    stopCompletionMotion();
    confirm.setAttribute("aria-disabled", "true");
    buttonLabel.textContent = "Completed";
    stage.classList.add("is-confirming");
  });
  stage.addEventListener("animationend", event => {
    if (event.target !== stage || event.animationName !== "completion-fade" || !stage.classList.contains("is-confirming")) return;
    if (document.activeElement === confirm) playButton.focus({ preventScroll: true });
    stage.classList.replace("is-confirming", "is-confirmed");
    status.textContent = "Timer expiry acknowledged.";
  });
})();
