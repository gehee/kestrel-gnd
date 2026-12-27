# gndscore.py KEYS LABEL...: against the true path: height, its steps, tilt, stand-in gates, and points of the ground, 1080p pixels.
# The ground's points: corners the tracker itself placed (run 'map', --plane 2), put where the true path has them, a 3 m cell each.
import sys,os,numpy as np
from scipy.ndimage import median_filter,uniform_filter1d
from segs import SEG,D,D24
sys.path.insert(0,D24+'/..'); import gfit2
sys.path.insert(0,D24); from score import pix
def load(k):
    P=np.load((D24 if k in 'ABCDEFGH' else D)+'/%s/ref.npz'%k); return P['t'],P['R'],P['C'],P['params'],P['good']
def pose(k,l):
    T=np.loadtxt(D+'/out/%s_%s.txt'%(l,k)); return T[T[:,13]>0]
def at(T,t):
    q,p=gfit2.interp_pose(T,np.clip(t,T[0,0],T[-1,0])); return gfit2.rotm(q).transpose(2,0,1),p      # world from camera
def corners(k,l): return np.array([[float(x) for x in s.split()[1:8]] for s in open(D+'/out/%s_%s.dump'%(l,k)) if s[0]=='C'])
def rays_to_ref(k,l,sd=.5,far=25):
    t,R,C,_,_=load(k); X=corners(k,l); X=X[(X[:,4]<sd)&(X[:,5]<far)&(X[:,0]>t[0])&(X[:,0]<t[-1])]
    s=[x.split() for x in open(D+'/out/%s_%s.dump'%(l,k)) if x[0]=='P']; S=np.array([[float(y) for y in x[1:5]] for x in s])
    i=np.clip(np.searchsorted(S[:,0],X[:,0]),0,len(S)-1); u=X[:,1:4]-S[i,1:4]                      # from the tracker's own camera then
    Cr=np.c_[[np.interp(X[:,0],t,C[:,j]) for j in range(3)]].T; RL,_=at(pose(k,l),X[:,0]); j=np.clip(np.searchsorted(t,X[:,0]),0,len(t)-1); RL2,_=at(pose(k,l),t[j])
    dR=np.einsum('nji,nkj->nik',R[j],RL2)                                                       # true world from the tracker's, at that picture
    return np.c_[X[:,0],Cr+np.einsum('nij,nj->ni',dR,u),X[:,4:6],X[:,3]]
def sgmap(k,cell=2.):
    # the ground by the true path's own points: cells that are flat within, and not above what is round them (no trees, roofs, cars)
    P=np.load(D+'/%s/pts.npz'%k); X=P['X'][(P['n']>=4)&(P['e']<1.5)]; c=np.floor(X[:,:2]/cell).astype(int); u,inv=np.unique(c,axis=0,return_inverse=True); inv=inv.ravel(); s=np.argsort(inv,kind='stable'); b=np.searchsorted(inv[s],np.arange(len(u)+1)); o=[]
    for n in range(len(u)):
        z=X[s[b[n]:b[n+1]],2]
        if len(z)>=5 and np.subtract(*np.percentile(z,[80,20]))<.6: o.append([*(u[n]+.5)*cell,np.median(z),np.median(abs(z-np.median(z))),len(z)])
    G=np.array(o); from scipy.spatial import cKDTree; T=cKDTree(G[:,:2]); keep=np.ones(len(G),bool)
    for n,g in enumerate(G):
        j=np.array(T.query_ball_point(g[:2],12)); d=np.hypot(*(G[j,:2]-g[:2]).T); low=G[j,2]-.12*d-.6; keep[n]=len(j)>=5 and (low>g[2]).sum()<.15*len(j) and (low>g[2]).sum()<4      # z is down: a neighbour much lower
    return G[keep]
def gmap(k,l='map',cell=3.):
    if os.path.exists(D+'/%s/pts.npz'%k): return sgmap(k)
    X=rays_to_ref(k,l); c=np.floor(X[:,1:3]/cell).astype(int); u,inv=np.unique(c,axis=0,return_inverse=True); inv=inv.ravel(); o=[]
    for n in range(len(u)):
        z=X[inv==n,3]
        if len(z)>=6: o.append([*(u[n]+.5)*cell,np.median(z),np.median(abs(z-np.median(z))),len(z)])
    return np.array(o)
def score(k,l):
    t,R,C,par,good=load(k); T=pose(k,l); m=(t>T[0,0])&(t<T[-1,0]); i=np.clip(np.searchsorted(T[:,0],t),1,len(T)-1); m&=(T[i,0]-T[i-1,0])<.2; RL,p=at(T,t)
    v=np.linalg.norm(np.gradient(C,axis=0),axis=1)/np.gradient(t); m&=uniform_filter1d(v,11)>2; e=p-C; r={}
    z=e[:,2]; r['z']=abs(z)[m]; b=np.median(z[m]); r['zb']=abs(z-b)[m]; s=uniform_filter1d(z,31); r['zf']=abs(z-s)[m]
    q=m[:-10]&m[10:]&(abs(t[10:]-t[:-10]-1)<.05); r['step']=abs(z[10:]-z[:-10])[q]; r['h']=np.hypot(e[:,0],e[:,1])[m]
    E=np.einsum('nij,njk->nik',RL.transpose(0,2,1)*0+RL,R)     # RL world-from-cam; R cam-from-world
    r['tilt']=np.degrees(np.hypot(E[:,2,1]-E[:,1,2],E[:,0,2]-E[:,2,0])/2)[m]
    def see(X):
        w=np.where(m)[0]; a=np.einsum('nij,nj->ni',R[w],X-C[w]); d=np.linalg.norm(X-C[w],axis=1); pa=pix(a,par)
        ok=(a[:,2]>.5)&(d<40)&(d>3)&(pa[:,0]>=0)&(pa[:,0]<1920)&(pa[:,1]>=0)&(pa[:,1]<1080); w=w[ok]
        b=np.einsum('nji,nj->ni',RL[w],X-p[w]); ok2=b[:,2]>.5; return w[ok2],pix(b[ok2],par)-pa[ok][ok2],d[ok][ok2]
    S=np.r_[0,np.cumsum(np.linalg.norm(np.diff(C,axis=0),axis=1))]; far=[]; gx=[]; sl=[]; gv=[]
    for g in [np.searchsorted(S,x) for x in np.arange(30,S[-1],15)]:
        w,e2,d=see(C[g]); q=(t[w]<t[g])&(t[w]>t[g]-12)&(d>=10); far+=list(np.linalg.norm(e2[q],axis=1))
    for X in gmap(k):
        w,e2,d=see(X[:3])
        if len(w)<8: continue
        gx+=list(np.linalg.norm(e2,axis=1)); gv+=list(abs(e2[:,1])); j=np.searchsorted(w,w+10); j2=np.minimum(j,len(w)-1); q=(j<len(w))&(w[j2]==w+10)
        n=np.where(q)[0]; ok=np.array([w[j2[a]]-w[a]==10 and j2[a]-a==10 for a in n],bool); n=n[ok] if len(n) else n; sl+=list(np.linalg.norm(e2[j2[n]]-e2[n],axis=1))
    r['far'],r['gnd'],r['slide']=map(np.array,(far,gx,sl)); return r
H=('z','zb','zf','step','h','tilt','far','gnd','slide'); N={'z':'height m','zb':'less its mean','zf':'fast part','step':'change in 1 s','h':'sideways m','tilt':'tilt deg','far':'gates px','gnd':'ground px','slide':'slide px/s'}
def line(r): return ' | '.join('%5.*f (%5.*f)'%(0 if h in('far','gnd','slide') else 2,np.median(r[h]),0 if h in('far','gnd','slide') else 2,np.percentile(r[h],90)) if len(r[h]) else '     -      ' for h in H)
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor
    K,L=sys.argv[1],sys.argv[2:]; print(' '*14+' | '.join('%-13s'%N[h] for h in H))
    with ProcessPoolExecutor(6) as ex: F={(k,l):ex.submit(score,k,l) for k in K for l in L}
    for l in L:
        if len(L)<4:
            for k in K: print('%-10s %s  '%(l,k),line(F[k,l].result()))
        print('%-10s ALL'%l,line({h:np.concatenate([F[k,l].result()[h] for k in K]) for h in H}))
