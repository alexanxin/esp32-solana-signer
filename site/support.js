// Sigly site: the support section. A slider sets the amount; the Solana Pay code on the device
// screen, the caption and the wallet link follow it. Without this file the page still shows the
// address and a ready-made 0.05 SOL code (assets/screens/support-qr.png).
(function () {
  "use strict";
  // Must stay equal to the address in README.md and in the page text: tests-web/support checks it.
  var ADDRESS = "soLANabAaNW6vwSUQaEF1dL7x6wmrCq2Mx97fiYsZHs";

  var scene = document.getElementById("support");
  if (!scene) return;

  // Copy button: puts the address on the clipboard exactly as shown on the page.
  var copyBtn = scene.querySelector("[data-copy-address]");
  var addrEl = scene.querySelector("[data-support-address]");
  if (copyBtn && addrEl) {
    var copyLabel = copyBtn.querySelector("[data-copy-label]"), resetTimer = 0;
    var shown = function (text) {
      copyLabel.textContent = text;
      clearTimeout(resetTimer);
      resetTimer = setTimeout(function () { copyLabel.textContent = ""; }, 2000);
    };
    var selectAddress = function () {   // fallback: select the text so Ctrl/Cmd+C works
      var range = document.createRange(); range.selectNodeContents(addrEl);
      var sel = getSelection(); sel.removeAllRanges(); sel.addRange(range);
    };
    copyBtn.addEventListener("click", function () {
      var text = addrEl.textContent.trim();
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(function () { shown("Copied"); }, function () { selectAddress(); shown("Press Ctrl+C"); });
      } else { selectAddress(); shown("Press Ctrl+C"); }
    });
  }

  var slider = document.getElementById("support-amount");
  if (!slider || typeof qrcode !== "function") return;

  var out = scene.querySelectorAll("[data-support-amount]");
  var link = scene.querySelector("[data-support-link]");
  var caption = document.querySelector(".stage__scan");
  var shot = document.createElement("canvas");
  shot.width = 480; shot.height = 640;
  var ctx = shot.getContext("2d");
  var family = getComputedStyle(document.body).fontFamily;

  // The slider counts in hundredths of a SOL, so the amount is always a clean decimal.
  function amountOf(hundredths) { return (hundredths / 100).toFixed(2).replace(/\.?0+$/, ""); }
  function urlOf(amount) { return "solana:" + ADDRESS + "?amount=" + amount; }

  function drawScreen(amount) {
    ctx.fillStyle = "#0a0d12"; ctx.fillRect(0, 0, 480, 640);
    ctx.textBaseline = "alphabetic"; ctx.textAlign = "left";
    ctx.fillStyle = "#8a8f98"; ctx.font = "400 22px " + family; ctx.fillText("Support Sigly", 33, 55);
    ctx.fillStyle = "#f2f3f5"; ctx.font = "700 52px " + family; ctx.fillText(amount + " SOL", 33, 106);

    var qr = qrcode(0, "M"); qr.addData(urlOf(amount)); qr.make();
    var n = qr.getModuleCount(), mod = Math.floor(264 / n), size = mod * n, pad = 22, box = size + 2 * pad;
    var x0 = Math.floor((480 - box) / 2), y0 = 140;
    ctx.fillStyle = "#fff"; ctx.beginPath(); ctx.roundRect(x0, y0, box, box, 18); ctx.fill();
    ctx.fillStyle = "#000";
    for (var r = 0; r < n; r++) for (var c = 0; c < n; c++) {
      if (qr.isDark(r, c)) ctx.fillRect(x0 + pad + c * mod, y0 + pad + r * mod, mod, mod);
    }

    var groups = ADDRESS.match(/.{1,4}/g);
    ctx.textAlign = "center"; ctx.textBaseline = "middle"; ctx.fillStyle = "#b8bcc4"; ctx.font = "500 21px " + family;
    ctx.fillText(groups.slice(0, 6).join(" "), 240, y0 + box + 34);
    ctx.fillText(groups.slice(6).join(" "), 240, y0 + box + 64);
    ctx.fillStyle = "#8a8f98"; ctx.font = "400 18px " + family; ctx.fillText("Scan with a Solana wallet", 240, 612);
  }

  var queued = false;
  function update() {
    var amount = amountOf(Number(slider.value));
    out.forEach(function (el) { el.textContent = amount; });
    if (link) link.setAttribute("href", urlOf(amount));
    if (caption) caption.textContent = "Scan to send " + amount + " SOL";
    slider.setAttribute("aria-valuetext", amount + " SOL");
    if (queued) return;
    queued = true;
    requestAnimationFrame(function () {   // one redraw per frame, however fast the slider moves
      queued = false;
      drawScreen(amountOf(Number(slider.value)));
      scene.dataset.deviceSrc = shot.toDataURL("image/png");   // the 3D screen reads this each frame
    });
  }

  slider.addEventListener("input", update);
  var ready = document.fonts && document.fonts.load ? Promise.all([document.fonts.load("700 52px " + family), document.fonts.load("400 22px " + family)]).catch(function () {}) : Promise.resolve();
  ready.then(update);
})();
