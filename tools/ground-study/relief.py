# relief.py KEYS: how flat the ground is, by the map in the true path's frame; and how much of the height error is a lean of the true path
import sys,numpy as np,gndscore
from scipy.spatial import cKDTree
for k in sys.argv[1]:
    G=gndscore.gmap(k); G=G[G[:,3]<.6]; A=np.c_[np.ones(len(G)),G[:,:2]-G[:,:2].mean(0)]; x=np.linalg.lstsq(A,G[:,2],rcond=None)[0]; e=G[:,2]-A@x; e=e[abs(e)<4]
    T=cKDTree(G[:,:2]); s=[]
    for R in (10,20,40):
        d=[]
        for g in G[::3]:
            j=T.query_ball_point(g[:2],R); 
            if len(j)>5: d.append(np.median(abs(G[j,2]-g[2])))
        s.append(np.median(d))
    t,R,C,_,_=gndscore.load(k); T0=gndscore.pose(k,'off'); m=(t>T0[0,0])&(t<T0[-1,0]); _,p=gndscore.at(T0,t[m]); z=p[:,2]-C[m,2]; B=np.c_[np.ones(m.sum()),C[m,:2]-C[m,:2].mean(0)]; y=np.linalg.lstsq(B,z,rcond=None)[0]
    dz=np.interp(t[m],np.arange(0),[]) if 0 else None
    hh=[]
    for c in C[m]:
        q,j=T.query(c[:2]) if False else cKDTree(G[:,:2]).query(c[:2])
        if q<4: hh.append(G[j,2]-c[2])
    print('%s: %d cells; whole field slope %.1f deg, off one plane %.2f m (90 %%: %.2f), low to high %.1f m; two spots 10/20/40 m apart differ %.2f %.2f %.2f m; flown %.1f m over it (%.1f-%.1f); tracker height err sd %.2f, less a lean of %.2f deg %.2f'%(k,len(G),np.degrees(np.hypot(*x[1:])),np.median(abs(e)),np.percentile(abs(e),90),np.percentile(G[:,2],95)-np.percentile(G[:,2],5),*s,np.median(hh),*np.percentile(hh,[10,90]),z.std(),np.degrees(np.hypot(*y[1:])),(z-B@y).std()))
