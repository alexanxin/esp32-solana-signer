// Phone-only behaviour: the menu button and the Dashboard / Signer tabs. Wide screens never run any of it.
(function () {
  var phone = window.matchMedia("(max-width: 719px)");
  var btn = document.querySelector(".topbar__menu");
  if (btn) {
    var close = function () { document.body.classList.remove("menu-open"); btn.setAttribute("aria-expanded", "false"); };
    btn.addEventListener("click", function () {
      var open = document.body.classList.toggle("menu-open");
      btn.setAttribute("aria-expanded", open ? "true" : "false");
    });
    document.querySelectorAll("#topnav a").forEach(function (a) { a.addEventListener("click", close); });
    document.addEventListener("keydown", function (e) { if (e.key === "Escape") close(); });
    phone.addEventListener("change", close);
  }
  var tabs = document.querySelectorAll(".modetabs [data-mode]");
  var img = document.querySelector("[data-mode-img]");
  var cap = document.querySelector("[data-mode-cap]");
  var views = {
    dash: ["assets/screens/card-7.webp", "Sigly dashboard with net worth and tokens.", "Your portfolio on your desk. The wallet stays locked."],
    sign: ["assets/screens/idle.png", "Sigly signer screen: send from your wallet app, phone connected.", "Phantom and Jupiter see Sigly as a Ledger. Only this mode unlocks the key."]
  };
  tabs.forEach(function (t) {
    t.addEventListener("click", function () {
      var v = views[t.dataset.mode];
      tabs.forEach(function (x) { x.setAttribute("aria-selected", x === t ? "true" : "false"); });
      img.src = v[0]; img.alt = v[1]; cap.textContent = v[2];
    });
  });
  // The first answer starts closed on a phone so the page is shorter.
  if (phone.matches) { var d = document.querySelector(".faq details[open]"); if (d) d.removeAttribute("open"); }
})();
