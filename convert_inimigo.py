import os, sys, shutil, subprocess

candidates = ["assets/skins/inimigo.png", "assets/skins/inimigo.webp", "assets/skins/inimigo.jpg"]
src = None
for p in candidates:
    if os.path.exists(p):
        src = p
        break

if not src:
    print("NO_SOURCE")
    sys.exit(2)

backup = src + ".bak"
try:
    shutil.copy2(src, backup)
    print(f"BACKUP_CREATED:{backup}")
except Exception as e:
    print("BACKUP_FAILED:" + str(e))

try:
    try:
        from PIL import Image
    except Exception:
        print('PIL_NOT_FOUND, installing...')
        subprocess.check_call([sys.executable, '-m', 'pip', 'install', '--user', 'Pillow'])
        from PIL import Image

    im = Image.open(src)
    im = im.convert('RGBA')
    im.save(src, format='PNG')
    print('CONVERTED:' + src)
except Exception as e:
    print('ERROR:' + str(e))
    sys.exit(3)
