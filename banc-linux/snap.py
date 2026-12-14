import sys, struct
from PIL import Image, ImageDraw, ImageFont
PAL=[(0,0,0),(0,0,170),(0,170,0),(0,170,170),(170,0,0),(170,0,170),(170,85,0),(170,170,170),
     (85,85,85),(85,85,255),(85,255,85),(85,255,255),(255,85,85),(255,85,255),(255,255,85),(255,255,255)]
font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf',15)
CW,CH=9,18
def render(path,out):
    d=open(path,'rb').read()
    cells=struct.unpack('<2000H',d[:4000]); cr,cc,vis,ins=d[4000],d[4001],d[4002],d[4003]
    im=Image.new('RGB',(80*CW,25*CH)); dr=ImageDraw.Draw(im)
    for i,v in enumerate(cells):
        ch=v&0xFF; a=v>>8; r,c=divmod(i,80)
        x,y=c*CW,r*CH
        dr.rectangle([x,y,x+CW-1,y+CH-1],fill=PAL[(a>>4)&7])
        u=bytes([ch]).decode('cp850') if ch>=32 else ' '
        if ch in (0x18,0x19,0x1a,0x1b): u='↑↓→←'[ch-0x18]
        if u.strip():
            # box chars stretched: draw with font
            dr.text((x,y-1),u,font=font,fill=PAL[a&15])
    if vis and cr<25:
        x,y=cc*CW,cr*CH
        dr.rectangle([x,y+(CH-3 if ins else 2),x+CW-1,y+CH-1],fill=(255,255,255))
    im.save(out)
for p in sys.argv[1:]:
    render(p,p[:-4]+'.png')
