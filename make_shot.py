from PIL import Image, ImageDraw
import os
os.makedirs('assets/skins', exist_ok=True)
size = 32
im = Image.new('RGBA', (size, size), (0,0,0,0))
d = ImageDraw.Draw(im)
d.ellipse((4,4,size-4,size-4), fill=(255,220,0,255))
im.save('assets/skins/shot.png')
print('SHOT_CREATED: assets/skins/shot.png')
