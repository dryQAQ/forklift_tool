from PIL import Image
from collections import Counter

im = Image.open(r'debug_shots\perception_file_scope_local_saved_2026-12-20.png').convert('RGB')
for box in [(30, 312, 270, 332), (30, 334, 270, 354)]:
    c = Counter(im.crop(box).getdata())
    print(box, c.most_common(8))
# Most common bright colors in the whole row
c = Counter(im.crop((28, 310, 275, 357)).getdata())
bright = [(col, n) for col, n in c.items() if sum(col) > 300]
bright.sort(key=lambda x: -x[1])
print('bright:', bright[:15])
