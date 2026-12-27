# seated.py KEYS LABEL...: gates dropped along the flight by the product's own Session (ar_score --seats): how far in height each is from where it was
# dropped, by the true path, whenever it comes into the picture again (m), and whether any was moved while in the picture.
import sys,numpy as np
from gndscore import *
for l in sys.argv[2:]:
    a=[]; far=[]; m=[0,0,0.]; n=0
    for k in sys.argv[1]:
        t,_,C,_,_=load(k); T=pose(k,l); off=lambda x: np.interp(x,T[:,0],T[:,7])-np.interp(x,t,C[:,2]); D0={}; Z={}
        for s in open(D+'/out/%s_%s.seats'%(l,k)):
            w=s.split(); x,i,z=float(w[1]),int(w[2]),float(w[5])
            if w[0]=='M': m[0]+=1; m[1]+=int(w[7]); m[2]=min(m[2] or 1e9,float(w[8]))
            if not t[0]<x<t[-1]: continue
            if w[0]=='D': D0[i]=z-off(x); n+=1
            if w[0]=='V' and i in D0: a.append(z-off(x)-D0[i])
    a=abs(np.array(a)); print('%-14s %3d gates, seen again %4d times, off by %.2f (%.2f) m; frames it was moved in %d, in sight %d, from no nearer than %.0f m'%(l,n,len(a),np.median(a),np.percentile(a,90),*m))
