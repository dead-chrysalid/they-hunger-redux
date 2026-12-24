# cpu2.py CODE MEGA n [orig-list] : frame time at n player places spread over the map (landmarks of crossings and starts)
import sys,re,os,json; sys.path.insert(0,'tools'); os.environ['MEGA_CODE']=os.path.abspath(sys.argv[1]).replace('\\','/')
import mega as M
M.R.SILENCE=120
m=M.Map(sys.argv[2]); P=[p.split(',') for p in sys.argv[3:]]
L=['god','notarget','fps_max 1000','@wait 60']
for i,(x,y,z,a) in enumerate(P): L+=['r_cpu_profile 0',f'test_place {x} {y} {z} {a}','@wait 150','r_cpu_profile 1',f'echo PLACE {i}','@wait 420']
t,e=M.run(m,'cpu',L,(1280,720),170)
place=None; out={}
for l in t.splitlines():
    k=re.match(r'\s*PLACE\s*(\d+)',l)
    if k: place=int(k[1])
    k=re.match(r'\s+(frame \(wall\)|renderer|rt submit|studio models)\s+([\d.]+)',l)
    if k and place is not None: out.setdefault(place,{})[k[1]]=float(k[2])
print(sys.argv[1],sys.argv[2],e)
for i in out: print('  ',P[i],out[i])
