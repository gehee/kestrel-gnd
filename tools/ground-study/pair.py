# pair.py KEYS A B: where there is no true path: how far B's place is from A's, and each from the barometer; how high it flew, how many corners were taken for ground
import sys,numpy as np
from segs import *
def P(l,k): return np.array([[float(y) for y in x.split()[1:12]] for x in open(D+'/out/%s_%s.dump'%(l,k)) if x[0]=='P'])
for k in sys.argv[1]:
    a,b=[P(l,k) for l in sys.argv[2:4]]; H=np.array([[float(x) for x in l.split()[1:3]] for l in open(SEG[k]['kar']) if l[:2]=='H ']); t=b[:,0]; pa=np.c_[[np.interp(t,a[:,0],a[:,i]) for i in (1,2,3)]].T; h=-np.interp(t,H[:,0],H[:,1]); d=b[:,1:4]-pa
    for s in np.arange(t[0],t[-1],20):
        m=(t>=s)&(t<s+20); n=np.where(m)[0]; print('%s %3.0f s: %5.1f m up; height moved %+.2f (most %.2f), sideways %.2f; from the barometer %+.2f, was %+.2f; on the plane %d, not %d'%(k,s-t[0],-pa[m,2].mean(),d[m,2].mean(),abs(d[m,2]).max(),np.hypot(d[m,0],d[m,1]).mean(),(b[m,3]-h[m]).mean(),(pa[m,2]-h[m]).mean(),b[n[-1],8]-b[n[0],8],b[n[-1],9]-b[n[0],9]))
