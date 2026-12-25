"""Draws the support screen for the Sigly site: a Solana Pay QR code on a device-sized screen.

    python3 site-3d/make_support_qr.py 0.05      # writes site/assets/screens/support-qr.png

The code holds exactly:  solana:<address>?amount=<amount>
The address is read from README.md (the Donations section), so the two cannot drift apart.
Needs: pip install segno pillow
"""
import re, sys, pathlib
import segno
from PIL import Image, ImageDraw, ImageFont

root = pathlib.Path(__file__).resolve().parent.parent
amount = sys.argv[1] if len(sys.argv) > 1 else "0.05"
addr = re.search(r"## Donations.*?`([1-9A-HJ-NP-Za-km-z]{32,44})`", (root / "README.md").read_text(), re.S).group(1)
url = f"solana:{addr}?amount={amount}"

W, H = 480, 640
img = Image.new("RGB", (W, H), "#0a0d12")
d = ImageDraw.Draw(img)
fonts = "/usr/share/fonts/opentype/inter/"
f = lambda n, s: ImageFont.truetype(fonts + n, s)
d.text((33, 34), "Support Sigly", font=f("Inter-Regular.otf", 22), fill="#8a8f98")
d.text((33, 64), f"{amount} SOL", font=f("Inter-Bold.otf", 52), fill="#f2f3f5")

qr = segno.make(url, error="m", micro=False)
n = qr.symbol_size(border=0)[0]
mod = 264 // n                       # whole pixels per module keeps the edges sharp
size = mod * n
pad = 22
box = size + 2 * pad
x0, y0 = (W - box) // 2, 140
d.rounded_rectangle((x0, y0, x0 + box, y0 + box), radius=18, fill="#ffffff")
for r, row in enumerate(qr.matrix):
    for c, v in enumerate(row):
        if v:
            d.rectangle((x0 + pad + c * mod, y0 + pad + r * mod, x0 + pad + (c + 1) * mod - 1, y0 + pad + (r + 1) * mod - 1), fill="#000000")

groups = [addr[i:i + 4] for i in range(0, len(addr), 4)]
mono = f("Inter-Medium.otf", 21)
lines = [" ".join(groups[:6]), " ".join(groups[6:])]
for i, t in enumerate(lines):
    d.text((W // 2, y0 + box + 34 + i * 30), t, font=mono, fill="#b8bcc4", anchor="mm")
d.text((W // 2, 612), "Scan with a Solana wallet", font=f("Inter-Regular.otf", 18), fill="#8a8f98", anchor="mm")
img.save(root / "site/assets/screens/support-qr.png")
print(url, "| modules:", n, "| px per module:", mod)
