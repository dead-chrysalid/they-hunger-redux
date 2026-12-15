import sys, random
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops
R="D:/Modding/theyhunger/They Hunger Redux/they-hunger-redux/repos/content/HungerRedux/resource/fonts/"
TG=R+"Trade-Gothic-Bold.otf"; VCR=R+"VCR_OSD_MONO_1.001.ttf"; FIRA=R+"FiraSans-Regular.ttf"
W,H=1300,470
def text_layer(txt,font,size,xy,stretch=(1,1),track=0,fill=255):
    f=ImageFont.truetype(font,size)
    # draw per char with tracking
    tmp=Image.new("L",(W*2,H),0); d=ImageDraw.Draw(tmp); x=0
    for ch in txt:
        d.text((x,0),ch,font=f,fill=fill); x+=d.textlength(ch,font=f)+track
    bbox=tmp.getbbox(); tmp=tmp.crop(bbox)
    tmp=tmp.resize((int(tmp.width*stretch[0]),int(tmp.height*stretch[1])),Image.LANCZOS)
    out=Image.new("L",(W,H),0); out.paste(tmp,xy); return out, tmp.size
def finish(mask_white, mask_red, name, jitter=True):
    # tear: shift a few horizontal slices (tracking damage)
    rnd=random.Random(7)
    def tear(m):
        a=np.array(m)
        if jitter:
            for _ in range(5):
                y=rnd.randrange(0,H-12); h=rnd.randrange(2,7); dx=rnd.choice([-6,-4,4,6,9])
                a[y:y+h]=np.roll(a[y:y+h],dx,axis=1)
        return Image.fromarray(a)
    w=tear(mask_white); r=tear(mask_red)
    white=np.array(w,dtype=np.float32)/255; red=np.array(r,dtype=np.float32)/255
    col=np.zeros((H,W,3),np.float32)
    col+=white[...,None]*np.array([236,234,222])
    col=col*(1-red[...,None])+red[...,None]*np.array([200,30,26])
    alpha=np.clip(white+red,0,1)
    # RGB misconvergence: shift red channel left, blue right
    img=np.dstack([col,alpha*255]).astype(np.float32)
    rs=np.roll(img[...,0]*alpha,-3,axis=1); bs=np.roll(img[...,2]*alpha,3,axis=1)
    ra=np.roll(alpha,-3,axis=1); ba=np.roll(alpha,3,axis=1)
    a2=np.clip(np.maximum(alpha,np.maximum(ra,ba)*0.8),0,1)
    out=np.zeros((H,W,4),np.float32)
    out[...,1]=img[...,1]*alpha
    out[...,0]=np.maximum(img[...,0]*alpha, rs*0.9)
    out[...,2]=np.maximum(img[...,2]*alpha, bs*0.9)
    # glow
    g=Image.fromarray((alpha*255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(10))
    ga=np.array(g,np.float32)/255*0.35
    a3=np.clip(a2+ga*(1-a2),0,1)
    rgb=np.where(a3[...,None]>0, out[...,:3]/np.maximum(a3[...,None],1e-3), 0)
    rgb=np.where(a2[...,None]>0.02, rgb, np.array([236,234,222])*0.9)
    # scanlines baked lightly
    rows=(np.arange(H)%3==0)[:,None]
    a3=a3*np.where(rows,0.78,1.0)
    res=np.dstack([np.clip(rgb,0,255),a3*255]).astype(np.uint8)
    Image.fromarray(res,"RGBA").save(name)

# Variant A: big tracked TG, red bar REDUX
w1,s1=text_layer("THEY HUNGER",TG,210,(20,20),stretch=(1.0,1.18),track=6)
bar=Image.new("L",(W,H),0); d=ImageDraw.Draw(bar)
by=20+s1[1]+22; d.rectangle([20,by,20+s1[0],by+86],fill=255)
red=bar
knock,sz=text_layer("R E D U X",VCR,70,(0,0))
k=Image.new("L",(W,H),0); k.paste(knock.crop((0,0,sz[0],sz[1])),(20+(s1[0]-sz[0])//2,by+(86-sz[1])//2))
red=ImageChops.subtract(red,k)
finish(w1,red,"logo_A.png")
# Variant B: THEY small VCR, HUNGER huge condensed, REDUX red VCR right-aligned
t,ts=text_layer("THEY",VCR,90,(26,10),track=20)
h,hs=text_layer("HUNGER",TG,300,(18,10+ts[1]+8),stretch=(1.12,1.15),track=4)
rx,rs_=text_layer("REDUX",VCR,64,(0,0),track=14)
r=Image.new("L",(W,H),0); r.paste(rx.crop((0,0,rs_[0],rs_[1])),(18+hs[0]-rs_[0], 10+ts[1]+8+hs[1]+18))
finish(ImageChops.add(t,h),r,"logo_B.png")
