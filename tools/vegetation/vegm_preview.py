import sys, struct, numpy as np
from PIL import Image, ImageDraw
def load(p):
    d=open(p,'rb').read(); n=struct.unpack_from('<I',d,8)[0]; o=12+24; parts=[]
    for _ in range(n):
        name=d[o:o+64].split(b'\0')[0].decode(); fl,nv,ni=struct.unpack_from('<3I',d,o+64); o+=76
        v=np.frombuffer(d,np.float32,nv*8,o).reshape(-1,8); o+=nv*32
        i=np.frombuffer(d,np.uint32,ni,o).reshape(-1,3); o+=ni*4
        parts.append((name,fl,v,i))
    return parts
def render(parts,texdir,size=360,yaw=0.6):
    allp=np.concatenate([v[:,:3] for _,_,v,_ in parts]); lo,hi=allp.min(0),allp.max(0); c=(lo+hi)/2; ext=max(hi-lo)*0.55
    cy,sy=np.cos(yaw),np.sin(yaw); img=np.zeros((size,size,3),np.float32)+0.25; zb=np.full((size,size),1e9,np.float32)
    L=np.array([0.4,-0.3,0.85]); L/=np.linalg.norm(L)
    for name,fl,v,ii in parts:
        tex=np.asarray(Image.open(f'{texdir}/{name[4:]}.png').convert('RGBA'),np.float32)/255; th,tw=tex.shape[:2]
        p=v[:,:3]-c; sx=((p[:,0]*cy-p[:,1]*sy)/ext*0.5+0.5)*size; sz=(0.5-p[:,2]/ext*0.5)*size; dep=p[:,0]*sy+p[:,1]*cy
        shade=0.45+0.55*np.clip(v[:,3:6]@L,0,1)
        for a,b,cc in ii:
            xs=np.array([sx[a],sx[b],sx[cc]]); ys=np.array([sz[a],sz[b],sz[cc]])
            x0,x1=int(max(0,xs.min())),int(min(size-1,xs.max()+1)); y0,y1=int(max(0,ys.min())),int(min(size-1,ys.max()+1))
            if x1<=x0 or y1<=y0: continue
            den=(ys[1]-ys[2])*(xs[0]-xs[2])+(xs[2]-xs[1])*(ys[0]-ys[2])
            if abs(den)<1e-9: continue
            gx,gy=np.meshgrid(np.arange(x0,x1)+0.5,np.arange(y0,y1)+0.5)
            w0=((ys[1]-ys[2])*(gx-xs[2])+(xs[2]-xs[1])*(gy-ys[2]))/den; w1=((ys[2]-ys[0])*(gx-xs[2])+(xs[0]-xs[2])*(gy-ys[2]))/den; w2=1-w0-w1
            ins=(w0>=0)&(w1>=0)&(w2>=0)
            if not ins.any(): continue
            u=((w0*v[a,6]+w1*v[b,6]+w2*v[cc,6])*tw).astype(int)%tw; vv=((w0*v[a,7]+w1*v[b,7]+w2*v[cc,7])*th).astype(int)%th
            z=w0*dep[a]+w1*dep[b]+w2*dep[cc]; col=tex[vv,u]
            ok=ins&(z<zb[y0:y1,x0:x1])
            if fl&1: ok&=col[...,3]>0.5
            zb[y0:y1,x0:x1][ok]=z[ok]
            s_=(w0*shade[a]+w1*shade[b]+w2*shade[cc])
            img[y0:y1,x0:x1][ok]=(col[...,:3]*s_[...,None])[ok]
    return Image.fromarray((np.clip(img,0,1)*255).astype(np.uint8))
names=sys.argv[2].split(','); vars_=['alpha','cut','cutlo']
sheet=Image.new('RGB',(360*3,370*len(names))); dr=ImageDraw.Draw(sheet)
for r,n in enumerate(names):
    for k,var in enumerate(vars_):
        sheet.paste(render(load(f'{sys.argv[1]}/models/{n}.{var}.vegm'),f'{sys.argv[1]}/textures'),(k*360,r*370+10)); dr.text((k*360+4,r*370),f'{n} {var}',fill=(255,255,255))
sheet.save(sys.argv[3])
