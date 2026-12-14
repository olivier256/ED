import sys
from PIL import Image, ImageDraw
fs=sys.argv[2:]; out=sys.argv[1]
ims=[Image.open(f) for f in fs]
W,H=ims[0].size
cols=2; rows=(len(ims)+1)//2
g=Image.new('RGB',(W*cols+10,(H+16)*rows),'white'); d=ImageDraw.Draw(g)
for i,im in enumerate(ims):
    x=(i%2)*(W+10); y=(i//2)*(H+16)
    d.text((x+2,y+1),fs[i].split('/')[-1],fill='black')
    g.paste(im,(x,y+14))
g.save(out)
