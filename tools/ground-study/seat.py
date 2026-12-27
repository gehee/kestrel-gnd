# seat.py KEYS [label]: a gate to stand on the ground at a spot: how far its foot is from the grass (m) when it is put at take-off height,
# at the height the tracker's own corners there gave on first sight (live, 3 or more within 4 m), or on the plane; as seen from the tracker's place then.
import sys,numpy as np,gndscore
from gndscore import *
def one(k,l):
    t,R,C,_,_=load(k); G=gmap(k); T=pose(k,l); X=rays_to_ref(k,l,1.,30); L=corners(k,l); L=L[(L[:,4]<1.)&(L[:,5]<30)&(L[:,0]>t[0])&(L[:,0]<t[-1])]
    _,p0=at(T,t[:3]); foot=C[:3,2].mean()+.1; S=np.array([[float(y) for y in x.split()[1:9]] for x in open(D+'/out/%s_%s.dump'%(l,k)) if x[0]=='P']); o=[]
    for g in G:
        w=np.hypot(X[:,1]-g[0],X[:,2]-g[1])<4; i=np.where(w)[0]
        if len(i)<3: continue
        n=min(len(i),8); t1=X[i[n-1],0]; use=i[:n]; true=g[2]             # (all in the true path's heights, moved by what the tracker was off by then)
        off=np.interp(t1,T[:,0],T[:,7])-np.interp(t1,t,C[:,2])
        flat=(0.0-off)-true; live=np.median(X[use,3])-true
        s=S[np.clip(np.searchsorted(S[:,0],t1),0,len(S)-1)]; q=s[1:3]; d=np.array([g[0],g[1]])-np.array([np.interp(t1,t,C[:,0]),np.interp(t1,t,C[:,1])]); pl=s[4]+s[5]*d[0]+s[6]*d[1]-off-true
        o.append((flat,live,pl,foot-true))
    return np.array(o)
if __name__=='__main__':
    l=sys.argv[2] if len(sys.argv)>2 else 'map'; A=[]
    for k in sys.argv[1]:
        o=one(k,l); A.append(o); print(k,len(o),'spots: at take-off height %.2f (%.2f), where its corners are %.2f (%.2f), on the plane %.2f (%.2f); the ground there against the take-off %.2f (%.2f)'%tuple(x for j in range(4) for x in (np.median(abs(o[:,j])),np.percentile(abs(o[:,j]),90))))
    o=np.concatenate(A); print('ALL',len(o),*['%.2f (%.2f)'%(np.median(abs(o[:,j])),np.percentile(abs(o[:,j]),90)) for j in range(4)])
