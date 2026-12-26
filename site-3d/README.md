# The 3D devices on the Sigly site

Sources for `site/assets/3d/`. The cases are design concepts: neither has been printed, and the fit
and button and LED positions are not checked on a real board.

```bash
blender -b -P blender/make_case.py -- sigly-case-A.glb   # CAD export of the case, kept outside this repo; writes sigly.glb
python3 blender/shrink_glb.py          # quantizes sigly.glb to about half the size
python3 blender/weld_normals.py        # merges near-identical vertices on the textured back
blender -b -P blender/make_mini.py     # writes ../site/assets/3d/mini.glb
npm ci --ignore-scripts && npm run build
```

The light layers behind the hero are rendered the same way, on pure black, and stacked with
`mix-blend-mode: screen`:

```bash
blender -b -P blender/make_layers.py   # renders beam, lime and dust into ../site/assets/
```

The share image `site/assets/og-v3.png` is `og/og.html` opened at 1200x630 and screenshotted. Its
`device.png` is a render of the concept case.

esbuild needs its platform binary, which `npm ci --ignore-scripts` installs as an optional package.
three.js is MIT licensed; its licence is in `site/assets/3d/THREE-LICENSE.txt`.
