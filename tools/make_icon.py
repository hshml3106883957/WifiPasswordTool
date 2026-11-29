from PIL import Image, ImageDraw, ImageFilter

SIZE = 1024
im = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))

# Rounded tile with a deep navy-to-teal gradient.
grad = Image.new("RGBA", (SIZE, SIZE))
g = grad.load()
for y in range(SIZE):
    for x in range(SIZE):
        t = (x + y) / (2 * (SIZE - 1))
        r = int(12 + 18 * t)
        gg = int(35 + 58 * t)
        b = int(61 + 63 * t)
        g[x, y] = (r, gg, b, 255)

mask = Image.new("L", (SIZE, SIZE), 0)
ImageDraw.Draw(mask).rounded_rectangle((28, 28, SIZE - 28, SIZE - 28), radius=220, fill=255)
im.paste(grad, (0, 0), mask)

draw = ImageDraw.Draw(im, "RGBA")

# Soft cyan glow behind the Wi-Fi arcs.
glow = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
gd = ImageDraw.Draw(glow)
cx, cy = 512, 742
for radius, width in ((190, 72), (320, 76), (450, 80)):
    gd.arc((cx - radius, cy - radius, cx + radius, cy + radius), 225, 315,
           fill=(46, 205, 245, 190), width=width)
glow = glow.filter(ImageFilter.GaussianBlur(34))
im.alpha_composite(glow)

# Crisp Wi-Fi arcs with round end caps.
def round_arc(draw, cx, cy, radius, start, end, width, fill):
    draw.arc((cx - radius, cy - radius, cx + radius, cy + radius), start, end,
             fill=fill, width=width)
    import math
    for angle in (start, end):
        ax = cx + radius * math.cos(math.radians(angle))
        ay = cy + radius * math.sin(math.radians(angle))
        draw.ellipse((ax - width / 2, ay - width / 2, ax + width / 2, ay + width / 2),
                     fill=fill)

for radius, width in ((190, 64), (320, 68), (450, 72)):
    round_arc(draw, cx, cy, radius, 224, 316, width, (245, 253, 255, 255))
draw.ellipse((cx - 62, cy - 62, cx + 62, cy + 62), fill=(245, 253, 255, 255))

# Small lock badge at the lower right.
lk = (708, 654, 916, 840)
draw.rounded_rectangle(lk, radius=34, fill=(8, 32, 54, 255),
                       outline=(46, 205, 245, 255), width=10)
sx, sy = 748, 674
draw.arc((sx, sy - 52, sx + 128, sy + 72), 180, 360, fill=(245, 253, 255, 255),
         width=18)
draw.rounded_rectangle((730, 690, 894, 812), radius=24, fill=(245, 253, 255, 255))
draw.ellipse((796, 726, 828, 758), fill=(8, 32, 54, 255))
draw.rounded_rectangle((803, 744, 821, 786), radius=9, fill=(8, 32, 54, 255))

# Hairline inner highlight.
draw.rounded_rectangle((29, 29, SIZE - 29, SIZE - 29), radius=219,
                       outline=(255, 255, 255, 28), width=3)

im.save("src/app.ico", sizes=[(16, 16), (20, 20), (24, 24), (32, 32),
                              (40, 40), (48, 48), (64, 64), (128, 128),
                              (256, 256)])
im.resize((512, 512), Image.LANCZOS).save("build/app_icon_preview.png")
print("icon written")
