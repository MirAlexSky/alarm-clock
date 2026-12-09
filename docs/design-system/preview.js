const themeControl = document.querySelector(".theme-control");
const themeSelectors = document.querySelectorAll("#theme, #settings-theme");
const timerMenu = document.querySelector("#timer-menu");
const activeExample = document.querySelector("#timers");
const activeCards = [...activeExample.querySelectorAll(".cards > .card")];
const activeCount = document.querySelector("#active-example-count");
const activeHeading = document.querySelector("#active");
const activeReset = document.querySelector("#active-example-reset");
const activeEmpty = document.querySelector("#active-example-empty");
const activeNote = document.querySelector("#active-example-note");
const savedPhases = activeExample.querySelectorAll("[data-sample-phase]");
const tray = document.querySelector(".tray");
const trayTrigger = tray.querySelector("summary");
const trayEntries = [...tray.querySelectorAll(".tray-entry")];
const trayRuns = tray.querySelector("[data-tray-runs]");
const trayCount = tray.querySelector("[data-tray-count]");
const trayReadout = tray.querySelector("[data-tray-readout]");
const trayIcon = tray.querySelector("[data-tray-icon]");
const trayRingingIcon = tray.querySelector("[data-tray-ringing-icon]");

themeControl.hidden = false;
for (const selector of themeSelectors) {
  selector.addEventListener("change", () => {
    document.documentElement.dataset.theme = selector.value;
    for (const control of themeSelectors) control.value = selector.value;
  });
}

const fadeControls = [...document.querySelectorAll(".fade-height-control")].map(control => ({
  control,
  slider: control.querySelector("input"),
  readout: control.querySelector("output")
}));

function updateFadeHeight(height) {
  document.documentElement.style.setProperty("--preview-list-fade", `${height}px`);
  for (const { slider, readout } of fadeControls) {
    slider.value = height;
    readout.value = `${height} px`;
  }
}

const defaultFadeHeight = getComputedStyle(document.documentElement).getPropertyValue("--size-list-fade");
updateFadeHeight(Number.parseInt(defaultFadeHeight, 10));
for (const { control, slider } of fadeControls) {
  control.hidden = false;
  slider.addEventListener("input", () => updateFadeHeight(slider.valueAsNumber));
}

const pulseCard = document.querySelector("#pulse-card");
const pulseSettings = document.querySelector(".pulse-settings");
const pulseCycles = document.querySelector("#pulse-cycles");
const defaultPulseStyle = getComputedStyle(pulseCard);
const defaultPulseCycles = defaultPulseStyle.getPropertyValue("--signal-pulse-cycles").trim();
const pulseSliders = [...pulseSettings.querySelectorAll(".pulse-setting input")].map(slider => ({
  slider,
  readout: pulseSettings.querySelector(`output[for="${slider.id}"]`),
  initial: Number.parseFloat(defaultPulseStyle.getPropertyValue(slider.dataset.cssProperty))
}));

function updatePulseSettings() {
  for (const { slider, readout } of pulseSliders) {
    const { cssProperty, cssUnit, displayUnit } = slider.dataset;
    pulseCard.style.setProperty(cssProperty, `${slider.value}${cssUnit}`);
    readout.value = `${slider.value} ${displayUnit}`;
    slider.setAttribute("aria-valuetext", readout.value);
  }
  pulseCard.style.setProperty("--signal-pulse-cycles", pulseCycles.value);
}

function stopPulseSample() {
  pulseCard.classList.remove("is-pulsing");
}

function resetPulseSettings() {
  stopPulseSample();
  for (const { slider, initial } of pulseSliders) slider.value = initial;
  pulseCycles.value = defaultPulseCycles;
  updatePulseSettings();
}

pulseSettings.addEventListener("input", updatePulseSettings);
document.querySelector("#pulse-play").addEventListener("click", () => {
  stopPulseSample();
  // Flush the class change before restarting the same CSS animation.
  void pulseCard.offsetWidth;
  pulseCard.classList.add("is-pulsing");
});
document.querySelector("#pulse-stop").addEventListener("click", stopPulseSample);
document.querySelector("#pulse-reset").addEventListener("click", resetPulseSettings);
pulseCard.addEventListener("animationend", stopPulseSample);
resetPulseSettings();
pulseSettings.hidden = false;

function revealMenuSample() {
  if (location.hash === "#timer-menu") timerMenu.open = true;
}

function updateActiveSample() {
  const count = activeCards.filter(card => !card.hidden).length;
  activeCount.textContent = count;
  activeEmpty.hidden = count !== 0;
  activeReset.hidden = count === activeCards.length;
  activeNote.hidden = ringingCard.hidden;
  for (const phase of savedPhases) {
    phase.hidden = document.getElementById(phase.dataset.samplePhase).hidden;
  }

  for (const link of trayEntries) {
    link.closest("li").hidden = document.querySelector(link.hash).hidden;
  }
  const indicator = trayEntries.find(link => !link.closest("li").hidden && link.hasAttribute("data-tray-indicator"));
  trayCount.textContent = count;
  trayRuns.hidden = count === 0;
  trayReadout.hidden = !indicator;
  trayReadout.textContent = indicator?.querySelector("time").textContent ?? "";
  trayIcon.hidden = !ringingCard.hidden;
  trayRingingIcon.hidden = ringingCard.hidden;
}

function updateStopSample() {
  const stopped = activeCards.find(card => location.hash === `#${card.id}-stopped`);
  if (!stopped || stopped.hidden) return;

  stopped.querySelector("details")?.removeAttribute("open");
  stopped.hidden = true;
  updateActiveSample();

  const nextControl = activeExample.querySelector(".cards > .card:not([hidden]) :is(summary, a.card-button)");
  (nextControl ?? activeHeading).focus();
}

activeReset.querySelector("a").addEventListener("click", () => {
  for (const card of activeCards) card.hidden = false;
  updateActiveSample();
  activeHeading.focus({ preventScroll: true });
});

tray.addEventListener("toggle", () => {
  if (tray.open && document.activeElement === trayTrigger) {
    tray.querySelector("li:not([hidden]) a, .tray-commands a").focus();
  }
});

tray.addEventListener("keydown", (event) => {
  if (tray.open && event.key === "Escape") {
    tray.open = false;
    trayTrigger.focus();
    event.preventDefault();
  }
});

document.addEventListener("click", (event) => {
  if (!tray.contains(event.target) || event.target.closest(".tray-panel a")) {
    tray.open = false;
  }
});

const pulseObserver = new IntersectionObserver(entries => {
  for (const { target, intersectionRatio } of entries) {
    target.classList.toggle("is-in-view", intersectionRatio >= 0.25);
  }
}, { threshold: 0.25 });
for (const card of document.querySelectorAll(".signal-card:not([data-manual-pulse])")) {
  pulseObserver.observe(card);
}

for (const menu of document.querySelectorAll(".context-menu")) {
  const trigger = menu.querySelector("summary");
  const items = [...menu.querySelectorAll(".menu-panel a[href]")];

  menu.addEventListener("toggle", () => {
    if (menu.open) items[0]?.focus();
  });

  menu.addEventListener("keydown", (event) => {
    if (!menu.open) return;

    if (event.key === "Escape") {
      menu.open = false;
      trigger.focus();
      event.preventDefault();
      return;
    }

    const isForward = event.key === "ArrowDown";
    if ((!isForward && event.key !== "ArrowUp") || items.length === 0) return;

    const current = items.indexOf(document.activeElement);
    const next = isForward
      ? (current + 1) % items.length
      : (current <= 0 ? items.length - 1 : current - 1);
    items[next].focus();
    event.preventDefault();
  });
}

window.addEventListener("hashchange", revealMenuSample);
window.addEventListener("hashchange", updateStopSample);
for (const link of document.querySelectorAll('a[href="#timer-menu"]')) {
  link.addEventListener("click", () => { timerMenu.open = true; });
}
revealMenuSample();
updateStopSample();
