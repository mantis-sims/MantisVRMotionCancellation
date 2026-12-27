# Builds the icon and the embedded UI logo from the supplied Mantis artwork.
from PIL import Image
sq = Image.open('assets/logo_square.png').convert('RGBA')
m = sq.crop(sq.getbbox())
side = int(max(m.size) * 1.06)
tile = Image.new('RGBA', (side, side), (0, 0, 0, 0))
tile.alpha_composite(m, ((side - m.width) // 2, (side - m.height) // 2))
tile.resize((256, 256), Image.LANCZOS).save('assets/app.ico', sizes=[(s, s) for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
w = Image.open('assets/logo_wide.png').convert('RGBA')
w.resize((720, round(720 * w.height / w.width)), Image.LANCZOS).save('assets/logo.png', optimize=True)
data = open('assets/logo.png', 'rb').read()
open('src/logo.h', 'w').write('static const unsigned char kLogo[] = {' + ','.join(map(str, data)) + '};\n')
