// One turn for the whole page. The Sigly only ever turns counter-clockwise (seen from above), so this angle only
// grows as you scroll down: slowly from the top, through the exploded view, round to the Mini, back to the Sigly,
// round to show its back, and on to the front again at the support section. Scrolling up plays it backwards.
// theta is that running angle in radians. device3d.js and exploded3d.js both read it, so they never disagree.
const PI = Math.PI;
export const TURN = {
  top: -0.5,            // front of the Sigly at the top of the page
  expStart: 0.05,       // as the exploded view takes over
  expEnd: 0.45,         // as it hands back, close to square again so the pairing screen reads
  miniRest: PI - 0.42,  // the Mini facing us, a little turned
  front: 2 * PI - 0.5,  // the Sigly's front again, after the Mini
  back: 2 * PI + (-PI + 0.62 + 2 * PI),   // the back, a little turned (same look as before)
  qr: 4 * PI - 0.5      // front again, for the support section
};
const $ = (id) => document.getElementById(id);

let sig = "", pts = [], rest = [];
function build() {
  const vh = innerHeight, mid = vh / 2;
  const top = (el) => el.getBoundingClientRect().top + scrollY;
  const box = (el) => { const r = el.getBoundingClientRect(); return [r.top + scrollY, r.height]; };
  const track = document.querySelector("[data-xv-track]");
  const mini = $("mini"), faq = $("faq"), get = $("get"), sup = $("support");
  pts = [[0, TURN.top]]; rest = [[0, TURN.top]];
  const add = (s, a) => { if (s > pts[pts.length - 1][0] + 1) pts.push([s, a]); };
  const sec = (id, f, a) => { const e = $(id); if (e) { const [t, h] = box(e); add(t + h * f, a); } };
  // Where the screen matters (the top, the dashboard, "See what you sign", hold, pairing) the Sigly stays almost square to the
  // visitor and only drifts. The big turn happens between sections, never while a screen is being read.
  sec("post-quantum", 0.5, TURN.top + 0.12);
  sec("modes", 0.5, TURN.top + 0.24);
  sec("screen", 0.5, TURN.top + 0.36);
  sec("hold", 0.5, TURN.top + 0.5);
  if (track) { const [t, h] = box(track); add(t + mid, TURN.expStart); add(t + h - mid, TURN.expEnd); }
  sec("pair", 0.3, TURN.expEnd + 0.05);
  sec("pair", 0.85, TURN.expEnd + 0.2);
  if (mini) {
    const [t, h] = box(mini);
    add(t, PI / 2);                  // edge-on: the Sigly dissolves into the Mini here
    add(t + h * 0.45, TURN.miniRest);
    add(t + h * 0.6, TURN.miniRest + 0.25);
    add(t + h, 1.5 * PI);            // edge-on again: the Mini dissolves back into the Sigly
    rest.push([t, TURN.miniRest], [t + h, TURN.front]);
  }
  if (faq) { const [t, h] = box(faq); add(t + h / 2, TURN.front); }
  if (get) { const [t, h] = box(get); add(t + h / 2, TURN.back); rest.push([t, TURN.back]); }
  if (sup) { const [t] = box(sup); add(t, TURN.qr); rest.push([t, TURN.qr]); }   // front again as the section reaches the middle, then it holds still for the code
}
function ready() {
  const key = innerHeight + ":" + document.documentElement.scrollHeight;
  if (key !== sig) { sig = key; build(); }
}
// theta at a scroll position (the line across the middle of the window). still: step between rest poses instead of turning.
export function thetaAt(s, still) {
  ready();
  if (still) { let a = rest[0][1]; for (const r of rest) if (s >= r[0]) a = r[1]; return a; }
  if (s <= pts[0][0]) return pts[0][1];
  for (let i = 1; i < pts.length; i++) {
    if (s <= pts[i][0]) { const [s0, a0] = pts[i - 1], [s1, a1] = pts[i]; return a0 + (a1 - a0) * (s - s0) / (s1 - s0); }
  }
  return pts[pts.length - 1][1];
}
export const centre = () => scrollY + innerHeight / 2;
