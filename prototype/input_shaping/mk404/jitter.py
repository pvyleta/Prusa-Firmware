import sys, numpy as np
sys.path.insert(0, '.')
from vcd_tool import load
moves=['A','B','C','D','E']; speeds=[40,100]
geo={'A':(160,0),'B':(0,140),'C':(140,140),'D':(160,140),'E':(160,20)}
def passes(run):
    # all XY step times, split where nothing steps for > 150 ms
    t=np.sort(np.concatenate([run['X'][0],run['Y'][0]]))
    cut=np.where(np.diff(t)>0.15)[0]
    b=np.concatenate([[t[0]],t[cut+1]]); e=np.concatenate([t[cut],[t[-1]]])
    return list(zip(b,e))
def analyse(run, a, t0, t1):
    ts=run[a][0]; m=(ts>=t0)&(ts<=t1); ts=ts[m]
    if len(ts)<50: return None
    n=len(ts); lo,hi=int(n*0.2),int(n*0.8)          # cruise part
    c=ts[lo:hi]; iv=np.diff(c)
    k=np.arange(len(c)); p=np.polyfit(c,k,1)         # ideal constant speed
    err=(k-np.polyval(p,c))                          # position error in steps at each step time
    # position error caused by step timing alone: (ideal time - real time) * speed, sampled per step
    ideal=(k-p[1])/p[0]; dt=(c-ideal)
    e=-dt*p[0]; e-=e.mean()                          # in steps
    fs=p[0]                                          # one sample per step, nearly uniform
    w=np.hanning(len(e)); S=np.abs(np.fft.rfft(e*w))*2/w.sum(); f=np.fft.rfftfreq(len(e),1/fs)
    band=(f>30)
    i=np.argmax(np.where(band,S,0))
    lowb=(f>30)&(f<1000)
    low=np.sqrt((np.abs(np.fft.rfft(e))[lowb]**2).sum()*2)/len(e)
    return dict(rate=p[0], iv_min=iv.min()*1e6, iv_max=iv.max()*1e6, iv_mean=iv.mean()*1e6,
                tj_rms=dt.std()*1e6, tj_pp=(dt.max()-dt.min())*1e6,
                pk_f=f[i], pk_um=S[i]*10.0, rms_um=e.std()*10.0, low_um=low*10.0)
for name in sys.argv[1:]:
    run=load('out/%s/Prusa_MK3S_VCD.vcd'%name); ps=passes(run)
    print('==',name,len(ps),'passes')
    tests=ps[1::2] if len(ps)>=20 else ps
    # trace order: reposition, test, reposition, test ...; the first reposition may be empty
    if len(ps)==19: tests=ps[0::2]
    i=0
    for v in speeds:
        for mv in moves:
            t0,t1=tests[i]; i+=1
            for a in 'XY':
                r=analyse(run,a,t0,t1)
                if r: print('%s %3d %s %7.0f st/s  interval %5.0f..%5.0f us  jitter rms %5.1f us | pos err rms %5.2f um, below 1 kHz %5.2f um, strongest tone %5.0f Hz %5.2f um' % (mv,v,a,r['rate'],r['iv_min'],r['iv_max'],r['tj_rms'],r['rms_um'],r['low_um'],r['pk_f'],r['pk_um']))
