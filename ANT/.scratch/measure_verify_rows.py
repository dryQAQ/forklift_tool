from PIL import Image
im = Image.open(r'.scratch\ellipsis_verify\verify_training.png').convert('RGB')
w, h = im.size
px = im.load()
# Find background runs in x=100 (column through list text area)
for y in range(180, 420):
    pass
# Find rows with bright text pixels (x 20..260) and light selected background.
rows = []
for y in range(180, 430):
    bright = sum(1 for x in range(20, 260) if sum(px[x, y]) > 400)
    sel = sum(1 for x in range(20, 260) if px[x, y] == (36, 66, 74))
    rows.append((y, bright, sel))
# Print transitions for bright counts and selected region
for y, b, s in rows:
    if b > 0 or s > 150:
        print(y, 'bright', b, 'selected', s)
