# sample.py PID SECONDS SYMBOL_DIRS... : where the main thread of a process is. Prints functions with their part of the time, own and with what they call
import ctypes as C, sys, time
from ctypes import wintypes as W
from collections import Counter
k=C.WinDLL('kernel32',use_last_error=True); d=C.WinDLL('dbghelp',use_last_error=True); ps=C.WinDLL('psapi')
H=C.c_void_p; D=C.c_uint64
k.OpenProcess.restype=H; k.OpenThread.restype=H; k.CreateToolhelp32Snapshot.restype=H
class TE(C.Structure): _fields_=[('s',W.DWORD),('u',W.DWORD),('tid',W.DWORD),('pid',W.DWORD),('p',W.LONG),('q',W.LONG),('f',W.DWORD)]
class ADDR(C.Structure): _fields_=[('Offset',D),('Segment',W.WORD),('Mode',C.c_int)]
class KDH(C.Structure): _fields_=[('Thread',D),('ThCallbackStack',W.DWORD),('ThCallbackBStore',W.DWORD),('NextCallback',W.DWORD),('FramePointer',W.DWORD),('KiCallUserMode',D),('KeUserCallbackDispatcher',D),('SystemRangeStart',D),('KiUserExceptionDispatcher',D),('StackBase',D),('StackLimit',D),('BuildVersion',W.DWORD),('RetpolineStubFunctionTableSize',W.DWORD),('RetpolineStubFunctionTable',D),('RetpolineStubOffset',W.DWORD),('RetpolineStubSize',W.DWORD),('Reserved0',D*2)]
class SF(C.Structure): _fields_=[('PC',ADDR),('Ret',ADDR),('Frame',ADDR),('Stack',ADDR),('BStore',ADDR),('Func',H),('Params',D*4),('Far',W.BOOL),('Virtual',W.BOOL),('Reserved',D*3),('Kd',KDH)]
class SYM(C.Structure): _fields_=[('SizeOfStruct',W.ULONG),('TypeIndex',W.ULONG),('Reserved',D*2),('Index',W.ULONG),('Size',W.ULONG),('ModBase',D),('Flags',W.ULONG),('Value',D),('Address',D),('Register',W.ULONG),('Scope',W.ULONG),('Tag',W.ULONG),('NameLen',W.ULONG),('MaxNameLen',W.ULONG),('Name',C.c_char*512)]
pid=int(sys.argv[1]); secs=float(sys.argv[2]); path=';'.join(sys.argv[3:])
p=H(k.OpenProcess(0x1F0FFF,False,pid))
d.SymSetOptions(0x2|0x10|0x4); d.SymInitialize.argtypes=[H,C.c_char_p,W.BOOL]; print('sym',d.SymInitialize(p,path.encode(),True))
snap=H(k.CreateToolhelp32Snapshot(4,0)); te=TE(); te.s=C.sizeof(te); T=[]
ok=k.Thread32First(snap,C.byref(te))
while ok:
    if te.pid==pid: T.append(te.tid)
    ok=k.Thread32Next(snap,C.byref(te))
# the main thread: the one with the most user time
def busy(t):
    h=H(k.OpenThread(0x1FFFFF,False,t)); a=[C.c_uint64() for _ in range(4)]; k.GetThreadTimes(h,*[C.byref(x) for x in a]); return a[3].value+a[2].value,h
B={t:busy(t)[0] for t in T}; time.sleep(.5)
best=max(T,key=lambda t:busy(t)[0]-B[t]) if len(sys.argv)<99 else T[0]
# prefer the oldest thread if it is about as busy
h=busy(T[0])[1]; print('threads',len(T),'busiest',best,'first',T[0])
buf=C.create_string_buffer(1232+16); off=(16-C.addressof(buf)%16)%16; ctx=C.addressof(buf)+off
d.StackWalk64.argtypes=[W.DWORD,H,H,H,H,H,H,H,H]; d.SymFromAddr.argtypes=[H,D,H,H]; k.GetThreadContext.argtypes=[H,H]; k.SuspendThread.argtypes=[H]; k.ResumeThread.argtypes=[H]
fa=C.cast(d.SymFunctionTableAccess64,H); gb=C.cast(d.SymGetModuleBase64,H)
own=Counter(); allof=Counter(); names={}
def name(a):
    if a not in names:
        s=SYM(); s.SizeOfStruct=88; s.MaxNameLen=511; x=C.c_uint64()
        if d.SymFromAddr(p,a,C.byref(x),C.byref(s)): names[a]=s.Name.decode('latin1')
        else:
            names[a]=hex(a)
    return names[a]
S=[]; end=time.time()+secs
def u64(o): return C.c_uint64.from_address(ctx+o).value
while time.time()<end:
    if k.SuspendThread(h)==0xffffffff: break
    C.memset(ctx,0,1232); C.c_uint32.from_address(ctx+0x30).value=0x10000B
    st=[]
    if k.GetThreadContext(h,ctx):
        f=SF(); f.PC.Offset=u64(0xF8); f.Stack.Offset=u64(0x98); f.Frame.Offset=u64(0xA0)
        for a in(f.PC,f.Stack,f.Frame): a.Mode=3
        for _ in range(40):
            if not d.StackWalk64(0x8664,p,h,C.byref(f),ctx,None,fa,gb,None) or not f.PC.Offset: break
            st.append(f.PC.Offset)
    k.ResumeThread(h); S.append(st); time.sleep(.0008)
for st in S:
    n=[name(a) for a in st]
    if n:
        own[n[0]]+=1
        for x in set(n): allof[x]+=1
N=len(S); print(N,'samples')
print('--- with what they call'); [print(f'{100*c/N:5.1f}% {n[:110]}') for n,c in allof.most_common(75)]
print('--- themselves'); [print(f'{100*c/N:5.1f}% {n[:110]}') for n,c in own.most_common(28)]
