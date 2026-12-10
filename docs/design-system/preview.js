const themeControl = document.querySelector(".theme-control");
const themeSelectors = document.querySelectorAll("#theme, #settings-theme");
const timerMenu = document.querySelector("#timer-menu");
const activeExample = document.querySelector("#timers");
const activeCards = [...activeExample.querySelectorAll(".cards > .card")];
const ringingCard = document.querySelector("#timer-finished");
const confirmTimer = ringingCard.querySelector("button");
const confirmLabel = confirmTimer.querySelector(".completion-button-label");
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

function removeActiveCard(card) {
  card.querySelector("details")?.removeAttribute("open");
  card.hidden = true;
  updateActiveSample();

  const nextControl = activeExample.querySelector(".cards > .card:not([hidden]) :is(summary, button.card-button)");
  (nextControl ?? activeHeading).focus();
}

function updateStopSample() {
  const stopped = activeCards.find(card => location.hash === `#${card.id}-stopped`);
  if (stopped && !stopped.hidden) removeActiveCard(stopped);
}

confirmTimer.addEventListener("click", () => {
  if (confirmTimer.getAttribute("aria-disabled") === "true") return;
  confirmTimer.setAttribute("aria-disabled", "true");
  confirmLabel.textContent = "Completed";
  ringingCard.classList.add("is-confirming");
});

ringingCard.addEventListener("animationend", (event) => {
  if (event.target === ringingCard) removeActiveCard(ringingCard);
});

activeReset.querySelector("a").addEventListener("click", () => {
  ringingCard.classList.remove("is-confirming");
  confirmTimer.removeAttribute("aria-disabled");
  confirmLabel.textContent = "Done";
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

for (const menu of document.querySelectorAll(".context-menu")) {
  const trigger = menu.querySelector("summary");
  const menuItems = ".menu-panel :is(a[href], button:enabled)";

  menu.addEventListener("toggle", () => {
    if (menu.open) menu.querySelector(menuItems)?.focus();
  });

  menu.addEventListener("keydown", (event) => {
    if (!menu.open) return;

    if (event.key === "Escape") {
      menu.open = false;
      trigger.focus();
      event.preventDefault();
      return;
    }

    const items = [...menu.querySelectorAll(menuItems)];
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

const movableRow = timerMenu.closest(".row");
const moveTimerButtons = [...timerMenu.querySelectorAll("[data-move-timer]")];
function updateMoveButtons() {
  moveTimerButtons[0].disabled = !movableRow.previousElementSibling;
  moveTimerButtons[1].disabled = !movableRow.nextElementSibling;
}

for (const button of moveTimerButtons) {
  button.addEventListener("click", () => {
    if (button.dataset.moveTimer === "-1") movableRow.previousElementSibling.before(movableRow);
    else movableRow.nextElementSibling.after(movableRow);
    timerMenu.open = false;
    updateMoveButtons();
    timerMenu.querySelector("summary").focus();
  });
}

window.addEventListener("hashchange", revealMenuSample);
window.addEventListener("hashchange", updateStopSample);
for (const link of document.querySelectorAll('a[href="#timer-menu"]')) {
  link.addEventListener("click", () => { timerMenu.open = true; });
}
revealMenuSample();
updateStopSample();

for (const kind of ["timer", "alarm"]) {
  const editActions = document.querySelector(`#${kind}-form .timer-settings-groups`);
  const newActions = editActions.cloneNode(true);
  const controlReferences = ["id", "for", "aria-labelledby", "aria-controls"];
  for (const element of newActions.querySelectorAll("[id], [for], [aria-labelledby], [aria-controls]")) {
    for (const attribute of controlReferences) {
      if (element.hasAttribute(attribute)) element.setAttribute(attribute, `${element.getAttribute(attribute)}-new`);
    }
  }
  document.querySelector(`#${kind}-new .timer-settings-groups`).replaceWith(newActions);
}
let stopSoundPreview;

for (const toggle of document.querySelectorAll('.timer-settings-switch input')) {
  const track = toggle.nextElementSibling;
  const fields = document.getElementById(toggle.getAttribute("aria-controls"));
  function updateActionGroup() {
    if (!toggle.checked && fields.querySelector(".timer-sound-preview[data-playing]")) {
      stopSoundPreview?.();
    }
    fields.hidden = !toggle.checked;
    track.classList.toggle("is-on", toggle.checked);
  }
  toggle.addEventListener("change", updateActionGroup);
  updateActionGroup();
}

for (const row of document.querySelectorAll(".timer-sound-row")) {
  const select = row.querySelector("select");
  const filePicker = row.querySelector('input[type="file"]');
  const customOption = select.querySelector('option[value="custom"]');
  const button = row.querySelector("button");
  const message = row.nextElementSibling;
  let selected = select.value;
  let customUrl;

  function resetSoundPreview() {
    if (button.hasAttribute("data-playing")) stopSoundPreview?.();
    message.hidden = true;
  }

  function showPlaybackState(playing) {
    const label = `${playing ? "Stop" : "Play"} ${button.dataset.sound} preview`;
    button.toggleAttribute("data-playing", playing);
    button.setAttribute("aria-label", label);
    button.title = label;
  }

  select.addEventListener("change", () => {
    if (select.value === "choose") {
      select.value = selected;
      filePicker.click();
      return;
    }
    resetSoundPreview();
    selected = select.value;
    select.title = select.selectedOptions[0].title;
  });

  filePicker.addEventListener("change", () => {
    const [file] = filePicker.files;
    if (!file) return;
    resetSoundPreview();
    if (customUrl) URL.revokeObjectURL(customUrl);
    customUrl = URL.createObjectURL(file);
    customOption.textContent = file.name.replace(/\.[^.]+$/, "") || file.name;
    customOption.title = file.name;
    customOption.hidden = false;
    customOption.disabled = false;
    select.value = selected = "custom";
    select.title = file.name;
    filePicker.value = "";
  });

  button.addEventListener("click", () => {
    const wasPlaying = button.hasAttribute("data-playing");
    stopSoundPreview?.();
    if (wasPlaying) return;

    message.hidden = true;
    const player = new Audio(selected === "custom" ? customUrl : selected);
    function stop() {
      if (stopSoundPreview !== stop) return;
      stopSoundPreview = undefined;
      player.pause();
      showPlaybackState(false);
    }
    function showError() {
      if (stopSoundPreview !== stop) return;
      stop();
      message.textContent = "This sound could not be played. Choose another sound or audio file.";
      message.hidden = false;
    }
    stopSoundPreview = stop;
    showPlaybackState(true);
    player.addEventListener("ended", stop, { once: true });
    player.addEventListener("error", showError, { once: true });
    player.play().catch(showError);
  });
}

for (const groups of document.querySelectorAll(".timer-settings-groups")) {
  const mode = groups.querySelector("[data-launch-mode]");
  const appButton = groups.querySelector("[data-installed-application]");
  const desktopCommand = groups.querySelector('[data-launch-command="desktop"]');
  const customCommand = groups.querySelector('[data-launch-command="custom"]');
  function updateLaunchCommand() {
    const custom = mode.value === "custom";
    appButton.hidden = custom;
    desktopCommand.hidden = custom;
    customCommand.hidden = !custom;
  }
  mode.addEventListener("change", updateLaunchCommand);
  updateLaunchCommand();
  groups.closest(".form-panel").querySelector(".form-actions a").addEventListener("click", () => stopSoundPreview?.());
}
window.addEventListener("hashchange", () => stopSoundPreview?.());
window.addEventListener("pagehide", () => stopSoundPreview?.());
