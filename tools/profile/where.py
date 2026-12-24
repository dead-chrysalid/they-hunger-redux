# where.py MEGA|they33 x,y,z,yaw : loads the map there and samples it
import sys,re,threading,time,subprocess,os; sys.path.insert(0,'tools'); import mega as M, regress as R; R.SILENCE=100
name=sys.argv[1]; x,y,z,a=sys.argv[2].split(','); orig=len(sys.argv)>3 and sys.argv[3]; m=M.Map(name); me=os.path.dirname(os.path.abspath(sys.argv[0]))
box=R.SANDBOX/f'{name}-where'; res=[]
def go():
    log=box/'output.txt'
    for _ in range(300):
        time.sleep(.5)
        if log.exists() and time.time()-log.stat().st_mtime<200 and 'SAMPLENOW' in log.read_text(errors='replace').replace('SAMPLE NOW','SAMPLENOW'): break
    pid=subprocess.run(['powershell','-NoProfile','-Command',f"(Get-CimInstance Win32_Process -Filter \"Name='xash3d.exe'\" | Where-Object {{ $_.ExecutablePath -like '*{name}-where*' }}).ProcessId"],capture_output=True,text=True).stdout.strip()
    w=os.getcwd(); res.append(subprocess.run([sys.executable,me+'/sample.py',pid,'10',w+'/engine/engine/x64/Release',w+'/engine/ref/gl/x64/Release',w+'/rtgl1/Build/x64-Release/Release'],capture_output=True,text=True))
if (box/'output.txt').exists(): (box/'output.txt').unlink()
th=threading.Thread(target=go); th.start()
t,e=M.run(m,'where',['god','fps_max 1000','@wait 100',f'test_place {x} {y} {z} {a}','@wait 200','r_cpu_profile 1','echo SAMPLENOW','@wait 1500'],(1280,720),170,original=orig or None); th.join()
print(e); i=[l for l in t.splitlines()]; j=max(k for k,l in enumerate(i) if 'cpu profile' in l); print('\n'.join(i[j:j+10])); print(res[0].stdout,res[0].stderr[-800:])
