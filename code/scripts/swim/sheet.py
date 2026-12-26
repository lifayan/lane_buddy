# sheet.py <framedir> <out.jpg> [cols] [thumb]: grid of frames, each captioned with its time in the clip
import sys, os
from PIL import Image, ImageDraw
d, out = sys.argv[1], sys.argv[2]
cols = int(sys.argv[3]) if len(sys.argv) > 3 else 10
th = int(sys.argv[4]) if len(sys.argv) > 4 else 160
fs = sorted(f for f in os.listdir(d) if f.endswith('.jpg'))
ims = [Image.open(os.path.join(d, f)) for f in fs]
w0, h0 = ims[0].size
s = th / max(w0, h0)
tw, thh = int(w0 * s), int(h0 * s)
rows = (len(ims) + cols - 1) // cols
sheet = Image.new('RGB', (cols * tw, rows * (thh + 14)), 'white')
dr = ImageDraw.Draw(sheet)
for i, (f, im) in enumerate(zip(fs, ims)):
    x, y = (i % cols) * tw, (i // cols) * (thh + 14)
    sheet.paste(im.resize((tw, thh)), (x, y))
    ms = int(f[2:9])
    dr.text((x + 2, y + thh + 1), f"{ms // 60000}:{ms // 1000 % 60:02d}.{ms % 1000 // 100}", fill='black')
sheet.save(out, quality=80)
print(out, sheet.size, len(ims))
