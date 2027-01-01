"""Иконка Road Watch: жёлтый дорожный знак на тёмном фоне, 256x256 RGBA."""

from PIL import Image, ImageDraw, ImageFont

S = 256
im = Image.new('RGBA', (S, S), (13, 15, 18, 255))
d = ImageDraw.Draw(im)

# знак: белый круг с красной каймой
cx = cy = S // 2
r_out = 82
r_in = 64
d.ellipse([cx - r_out, cy - r_out, cx + r_out, cy + r_out], fill=(210, 40, 40, 255))
d.ellipse([cx - r_in, cy - r_in, cx + r_in, cy + r_in], fill=(250, 250, 245, 255))

# число 60
f = ImageFont.truetype('C:/Windows/Fonts/arialbd.ttf', 74)
d.text((cx, cy - 4), '60', fill=(20, 20, 20, 255), font=f, anchor='mm')

im.save(r'C:\qemu-volvo\roadwatch\app\icon.png')
print('иконка записана', im.size)
