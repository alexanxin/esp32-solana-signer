// Sigly site: press-and-hold demo, device tilt, light parallax. Everything on the page is
// readable without this file; it only adds the interactions.
(function () {
  "use strict";

  var HOLD_MS = 1500;
  var reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)");
  var wide = window.matchMedia("(min-width: 1080px)");

  var device = document.querySelector("[data-device]");
  var button = document.querySelector("[data-hold-button]");
  var stateEl = document.querySelector("[data-hold-state]");
  var labelEl = document.querySelector("[data-device-label]");
  var buttonText = button && button.querySelector(".holdbtn__text");
  var targets = [device, button].filter(Boolean);

  var IDLE = { note: "Demo only. Nothing is sent.", label: "hold to sign", btn: "Hold to sign" };
  var timer = null;
  var resetTimer = null;
  var holding = false;

  function setAll(cls, on) {
    targets.forEach(function (el) { el.classList.toggle(cls, on); });
  }
  // Words change the way transitions-dev "text states swap" does: the old words leave upward with a blur (150 ms), the new
  // ones rise in from below. With reduced motion they simply change.
  function swap(el, next) {
    if (!el || el._want === next) return;
    el._want = next;
    if (reduceMotion.matches) { el.textContent = next; return; }
    if (el._busy) return;   // the swap in flight lands on the latest words
    el._busy = true; el.classList.add("t-text-swap", "is-exit");
    setTimeout(function () {
      el.textContent = el._want;
      el.classList.remove("is-exit"); el.classList.add("is-enter-start");
      void el.offsetHeight;   // reflow, so the next change animates
      el.classList.remove("is-enter-start");
      el._busy = false;
    }, 150);
  }
  function show(note, label, btn) {
    swap(stateEl, note);
    if (labelEl) labelEl.textContent = label;   // the flat drawing's label (the 3D screen swaps its own)
    swap(buttonText, btn);
  }
  // Let go early: the button shakes once (transitions-dev "error state shake") and the note turns red for a moment.
  function shake(el) {
    if (!el || reduceMotion.matches) return;
    el.classList.remove("is-shaking"); void el.offsetWidth; el.classList.add("is-shaking");
    setTimeout(function () { el.classList.remove("is-shaking"); }, 300);
  }

  function start(e) {
    if (holding) return;
    if (document.querySelector("[data-stage]").classList.contains("is-support")) return;   // the code is on screen: no demo press
    if (e && e.type === "pointerdown" && e.button !== 0) return;
    clearTimeout(resetTimer);
    holding = true;
    if (device) device.classList.add("has-pressed");   // they found it: the invitation pulse on the screen stops for good
    if (stateEl) stateEl.classList.remove("is-error");
    setAll("is-signed", false);
    if (stateEl) stateEl.classList.remove("is-signed");
    // restart the transition from empty
    void (device && device.getBoundingClientRect());
    setAll("is-holding", true);
    show("Keep holding…", "keep holding", "Keep holding…");
    timer = setTimeout(done, HOLD_MS);
  }

  function done() {
    holding = false;
    setAll("is-holding", false);
    setAll("is-signed", true);
    if (stateEl) stateEl.classList.add("is-signed");
    show("Signed. (Demo: nothing was sent.)", "signed", "Signed");
    resetTimer = setTimeout(reset, 2600);
  }

  function cancel() {
    if (!holding) return;
    holding = false;
    clearTimeout(timer);
    setAll("is-holding", false);
    show("Let go early. Nothing signed.", "nothing signed", "Hold to sign");
    if (stateEl) stateEl.classList.add("is-error");
    shake(button); shake(device);
    resetTimer = setTimeout(reset, 2200);
  }

  function reset() {
    setAll("is-signed", false);
    if (stateEl) { stateEl.classList.remove("is-signed"); stateEl.classList.remove("is-error"); }
    show(IDLE.note, IDLE.label, IDLE.btn);
  }

  targets.forEach(function (el) {
    el.addEventListener("pointerdown", function (e) {
      if (el.setPointerCapture && e.pointerId !== undefined) {
        try { el.setPointerCapture(e.pointerId); } catch (_) {}
      }
      start(e);
    });
    el.addEventListener("pointerup", cancel);
    el.addEventListener("pointercancel", cancel);
    el.addEventListener("lostpointercapture", cancel);
    el.addEventListener("contextmenu", function (e) { e.preventDefault(); });
    el.addEventListener("keydown", function (e) {
      if ((e.key === " " || e.key === "Enter") && !e.repeat) { e.preventDefault(); start(); }
    });
    el.addEventListener("keyup", function (e) {
      if (e.key === " " || e.key === "Enter") { e.preventDefault(); cancel(); }
    });
    el.addEventListener("blur", cancel);
  });

  // Device tilt follows the pointer a little, on wide screens only.
  var tilt = device;
  if (tilt) {
    window.addEventListener("pointermove", function (e) {
      if (!wide.matches || reduceMotion.matches || holding || e.pointerType !== "mouse") return;
      var x = e.clientX / window.innerWidth - 0.5;
      var y = e.clientY / window.innerHeight - 0.5;
      tilt.style.setProperty("--ry", (-8 + x * 10).toFixed(2) + "deg");
      tilt.style.setProperty("--rx", (4 - y * 8).toFixed(2) + "deg");
    }, { passive: true });
  }

  // The pinned device moves up ahead of the footer, so it stays beside the payment code and never covers the footer text.
  var stage = document.querySelector("[data-stage]");
  var foot = document.querySelector(".foot");
  if (stage && foot) {
    var lifted = 0, queued = 0;
    var lift = function () {
      queued = 0;
      var next = 0;
      if (window.matchMedia("(min-width: 1080px)").matches) {
        next = Math.max(0, Math.round(stage.getBoundingClientRect().bottom + lifted + 8 - foot.getBoundingClientRect().top));
      }
      if (next !== lifted) { lifted = next; stage.style.marginTop = next ? -next + "px" : ""; }
    };
    var queueLift = function () { if (!queued) queued = requestAnimationFrame(lift); };
    addEventListener("scroll", queueLift, { passive: true });
    addEventListener("resize", queueLift);
    queueLift();
  }

  // While the support section is in the middle of the window the device shows the payment code and holds still.
  var supportScene = document.getElementById("support");
  if (stage && supportScene && "IntersectionObserver" in window) {
    new IntersectionObserver(function (entries) {
      stage.classList.toggle("is-support", entries[0].isIntersecting);
    }, { rootMargin: "-50% 0px -49% 0px" }).observe(supportScene);
  }

  // The pinned device is the Sigly with a screen, so it also steps aside beside the Sigly Mini section.
  var miniScene = document.getElementById("mini");
  if (stage && miniScene && "IntersectionObserver" in window) {
    new IntersectionObserver(function (entries) {
      stage.classList.toggle("is-mini", entries[0].isIntersecting);
    }, { rootMargin: "-50% 0px -49% 0px" }).observe(miniScene);
  }

  // The pinned device also steps aside while the exploded view has the middle of the screen.
  var insideScene = document.getElementById("inside");
  if (stage && insideScene && "IntersectionObserver" in window) {
    new IntersectionObserver(function (entries) {
      stage.classList.toggle("is-exploded", entries[0].isIntersecting);
    }, { rootMargin: "-62% 0px -37% 0px" }).observe(insideScene);
  }

  // Light parallax: deeper layers drift a few pixels as a scene passes. Wide screens only.
  var scenes = Array.prototype.slice.call(document.querySelectorAll("[data-scene]"));
  var ticking = false;
  function parallax() {
    ticking = false;
    var vh = window.innerHeight;
    var on = wide.matches && !reduceMotion.matches;
    scenes.forEach(function (scene) {
      var r = scene.getBoundingClientRect();
      if (r.bottom < -200 || r.top > vh + 200) return;
      var p = on ? Math.max(-1, Math.min(1, (r.top + r.height / 2 - vh / 2) / vh)) : 0;
      scene.querySelectorAll("[data-depth]").forEach(function (el) {
        var d = parseFloat(el.getAttribute("data-depth")) || 0;
        el.style.transform = p ? "translate3d(0," + (p * d * 14).toFixed(1) + "px,0)" : "";
      });
    });
  }
  function onScroll() {
    if (!ticking) { ticking = true; window.requestAnimationFrame(parallax); }
  }
  window.addEventListener("scroll", onScroll, { passive: true });
  window.addEventListener("resize", onScroll, { passive: true });
  parallax();
})();

/* Screenshot strips become one-at-a-time swipes on phones (the CSS decides when). Without this script the
   whole strip still shows. */
(function () {
  document.querySelectorAll("img[data-panels]").forEach(function (img) {
    var n = +img.dataset.panels, box = document.createElement("div"), inner = document.createElement("div"),
      dots = document.createElement("div");
    box.className = "swipe"; inner.className = "swipe__inner"; dots.className = "swipe__dots";
    dots.setAttribute("aria-hidden", "true");
    box.style.setProperty("--panels", n);
    img.before(box); box.appendChild(inner); inner.appendChild(img); box.after(dots);
    for (var i = 0; i < n; i++) {
      var snap = document.createElement("span");
      snap.style.left = (100 * i / n) + "%";
      inner.appendChild(snap);
      dots.appendChild(document.createElement("i"));
    }
    function mark() {
      var max = box.scrollWidth - box.clientWidth, at = max > 0 ? Math.round(box.scrollLeft / max * (n - 1)) : 0;
      for (var j = 0; j < n; j++) dots.children[j].classList.toggle("is-on", j === at);
    }
    box.addEventListener("scroll", mark, { passive: true });
    var narrow = matchMedia("(max-width: 719px)");
    function reach() {   // keyboard users can scroll it with the arrow keys
      if (narrow.matches) { box.tabIndex = 0; box.setAttribute("role", "region"); box.setAttribute("aria-label", "Screens, scroll sideways"); }
      else { box.removeAttribute("tabindex"); box.removeAttribute("role"); box.removeAttribute("aria-label"); }
    }
    narrow.addEventListener("change", reach); reach(); mark();
  });
})();



/* screenshots fade in from the bottom edge and out under the header */
(function () {
  var shots = document.querySelectorAll(".shot, .scene__figure"), queued = false;
  if (!shots.length || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
  function paint() {
    queued = false;
    var h = innerHeight, band = h * 0.15;
    shots.forEach(function (el) {
      var r = el.getBoundingClientRect(),
        t = Math.max(0, Math.min(1, (h - r.top) / band, (r.bottom - 72) / band));
      (el.querySelector("img") || el).style.opacity = (0.3 + 0.7 * t * t * (3 - 2 * t)).toFixed(3);
    });
  }
  function ask() { if (!queued) { queued = true; requestAnimationFrame(paint); } }
  addEventListener("scroll", ask, { passive: true });
  addEventListener("resize", ask);
  paint();
})();



// Pairing: the three steps light up one after the other as the section scrolls by; without scripting or with reduced motion the last step shows.
(function () {
  var seq = document.querySelector("[data-pairseq]"), sec = document.getElementById("pair");
  if (!seq || !sec || window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
  var wide = window.matchMedia("(min-width: 1080px)"), tick = 0;
  function step() {
    tick = 0;
    if (!wide.matches) { seq.setAttribute("data-step", "2"); seq.setAttribute("data-static", ""); return; }
    seq.removeAttribute("data-static");
    var r = sec.getBoundingClientRect(), span = Math.max(1, r.height - innerHeight);
    var p = Math.min(1, Math.max(0, -r.top / span));
    seq.setAttribute("data-step", p < 0.3 ? "1" : p < 0.62 ? "2" : "3");
  }
  function queue() { if (!tick) tick = requestAnimationFrame(step); }
  addEventListener("scroll", queue, { passive: true }); addEventListener("resize", queue); step();
})();
