# The 3D devices on the Sigly site

Sources for `site/assets/3d/`. The cases are design concepts: they have not been printed, and their
dimensions and the Mini's button and LED positions are not measured from a board.

```bash
blender -b -P blender/make_device.py   # writes ../site/assets/3d/sigly.glb
blender -b -P blender/make_mini.py     # writes ../site/assets/3d/mini.glb
npm ci --ignore-scripts && npm run build
```

esbuild needs its platform binary, which `npm ci --ignore-scripts` installs as an optional package.
three.js is MIT licensed; its licence is in `site/assets/3d/THREE-LICENSE.txt`.
