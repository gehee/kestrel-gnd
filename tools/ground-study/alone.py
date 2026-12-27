# alone.py KEYS NAME=args ...: GPS and barometer taken away 10 s into each flight, the tracker by itself from there: how far it goes wrong, and its metres
import sys,numpy as np,run,gndscore
from segs import D
from concurrent.futures import ThreadPoolExecutor
S={k:v[1] for k,v in run.S24.items()}; S.update({k:v['from'] for k,v in run.SEG.items()})
def err(k,n):
    t,R,C,_,_=gndscore.load(k); P=np.array([[float(x) for x in l.split()[1:16]] for l in open(D+'/out/%s_%s.dump'%(n,k)) if l[0]=='P']); t0=S[k]+11
    j=(t>t0)&(t<P[-1,0]); T=t[j]; c=C[j]; p=np.c_[[np.interp(T,P[:,0],P[:,i]) for i in (1,2,3)]].T; o={}
    RL=gndscore.gfit2.rotm(P[np.clip(np.searchsorted(P[:,0],T),0,len(P)-1),11:15]).transpose(2,0,1); E=np.einsum('nji,nkj->nik',R[j],RL); yaw=np.degrees(np.arctan2(E[:,1,0]-E[:,0,1],E[:,0,0]+E[:,1,1]))   # true from its own
    v=np.linalg.norm(np.gradient(c,axis=0),axis=1)/np.gradient(T); mv=v>2
    for w in (50,100,300):
        a=np.where(mv[:-w])[0][::5]; a=a[T[a+w]-T[a]<w/10+.1]; h=[];z=[];sc=[]
        for i in a:
            q,r=p[i:i+w+1]-p[i],c[i:i+w+1]-c[i]; g=np.radians(np.median(yaw[max(0,i-5):i+1])); Z=np.array([[np.cos(g),-np.sin(g)],[np.sin(g),np.cos(g)]]); q[:,:2]=q[:,:2]@Z.T   # from the heading it had then
            h.append(np.hypot(*(q[-1]-r[-1])[:2])); z.append(abs(q[-1,2]-r[-1,2])); sc.append(np.linalg.norm(np.diff(q[::5],axis=0),axis=1).sum()/max(1,np.linalg.norm(np.diff(r[::5],axis=0),axis=1).sum()))
        o[w]=(h,z,sc)
    return o
if __name__=='__main__':
    K=sys.argv[1]; Q=[a.split('=',1) for a in sys.argv[2:]]
    with ThreadPoolExecutor(5) as ex: list(ex.map(run.run,[(n,k,a.split()+['--alone','%.2f'%(S[k]+10)]+([] if '--plane' in a else ['--plane','2']),'plane') for n,a in Q for k in K]))
    print(' '*14+'   '.join('after %2d s: sideways, height, length'%(w//10) for w in (50,100,300)))
    for n,a in Q:
        E=[err(k,n) for k in K]; o=[]
        for w in (50,100,300):
            h,z,s=[np.concatenate([e[w][i] for e in E]) for i in range(3)]; o.append('%5.1f (%5.1f)  %5.1f (%5.1f)  %.2f sd %.2f'%(np.median(h),np.percentile(h,90),np.median(z),np.percentile(z,90),np.median(s),np.std(s)))
        print('%-12s'%n,'   '.join(o),' ',a)
