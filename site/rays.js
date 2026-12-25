/* The light layers drift at their own speeds with the pointer and the scroll */
(function () {
  var rays = document.querySelector(".rays"), queued = false, mx = 0, my = 0;
  if (!rays || matchMedia("(prefers-reduced-motion: reduce)").matches) return;
  function paint() { queued = false; rays.style.setProperty("--mx", mx); rays.style.setProperty("--my", my); rays.style.setProperty("--sy", Math.min(scrollY, innerHeight)); }
  function ask() { if (!queued) { queued = true; requestAnimationFrame(paint); } }
  addEventListener("pointermove", function (e) { mx = e.clientX / innerWidth * 2 - 1; my = e.clientY / innerHeight * 2 - 1; ask(); }, { passive: true });
  addEventListener("scroll", ask, { passive: true });
})();
