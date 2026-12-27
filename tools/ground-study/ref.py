# ref.py KEY: the fitted path (fit/, fitbad/) levelled by the accelerometer, timed by the gyro -> KEY/ref.npz, and the ground's points -> KEY/pts.npz
# (d24/ref2.py for these flights: the camera's tilt from segs.py, exact picture times, and the points kept.)
import sys,os,numpy as np,pycolmap as p
from scipy.spatial.transform import Rotation as Rr, Slerp
from scipy.optimize import least_squares
from segs import SEG,D
sys.path.insert(0,os.path.expanduser('~/Sandbox/ar-racing-analysis/pose-audit')); import gfit2
k=sys.argv[1]; s=SEG[k]; d=D+'/'+k; OFF=float(open(d+'/off').read()); N=np.load(D+'/n_%s.npz'%s['ses'])
def get(m):
    r=p.Reconstruction(d+'/'+m); ims=sorted([i for i in r.images.values() if i.has_pose],key=lambda i:i.name)
    f=lambda i:i.cam_from_world() if callable(i.cam_from_world) else i.cam_from_world
    return r,np.array([int(i.name[1:6])/10 for i in ims]),np.array([f(i).rotation.matrix() for i in ims]),np.array([i.projection_center() for i in ims])
r,t,R,C=get('fit'); G=N['G']; G=G[np.r_[True,np.diff(G[:,0])>0]]; sg=Slerp(G[:,0],Rr.from_quat(np.c_[G[:,2:5],G[:,1]]))
i=np.array([a for a in range(len(t)-3) if abs(t[a+3]-t[a]-.3)<.02]); ar=Rr.from_matrix(np.einsum('nij,nkj->nik',R[i+3],R[i])).magnitude()
def mis(o):
    a,b=t[i]+o,t[i+3]+o; m=(a>G[0,0])&(b<G[-1,0]); return np.degrees(np.median(abs((sg(b[m])*sg(a[m]).inv()).magnitude()-ar[m])))
o=min(np.arange(OFF-.3,OFF+.3,.01),key=mis); o=min(np.arange(o-.015,o+.015,.001),key=mis)
def level(t,R,C):
    S=N['S102']; a=np.radians(s['tilt']); sn,cs=np.sin(a),np.cos(a); M=np.array([[0,-1,0],[sn,0,-cs],[cs,0,sn]])
    ts=S[:,0]-.006-o; q=(ts>t[0])&(ts<t[-1]); ts=ts[q]; fb=S[q,1:4]/2048*9.80665; Rw=Slerp(t,Rr.from_matrix(R.transpose(0,2,1)))(ts).as_matrix(); dt=np.gradient(ts); W=[]
    for i in range(1,len(t)-12):
        b=i+10
        if np.all(np.diff(t[i-1:b+2])<.15):
            h=(ts>=t[i])&(ts<t[b])
            if h.sum()>=40: W.append((t[b]-t[i],(C[b+1]-C[b-1])/(t[b+1]-t[b-1])-(C[i+1]-C[i-1])/(t[i+1]-t[i-1]),h))
    f1=np.array([np.einsum('nij,jk,nk,n->i',Rw[h],M,fb[h],dt[h]) for _,_,h in W]); f2=np.array([np.einsum('nij,jk,n->ik',Rw[h],M,dt[h]) for _,_,h in W]); T=np.array([w[0] for w in W]); dv=np.array([w[1] for w in W])
    mod=lambda x,w=slice(None):(x[0]*(f1[w]-f2[w]@x[3:6]+np.outer(T[w],Rr.from_rotvec([x[1],x[2],0]).as_matrix()@[0,0,9.80665]))-dv[w]).ravel()
    fit=lambda w:least_squares(lambda x:mod(x,w),[1,0,0,0,0,0],loss='soft_l1',f_scale=.5).x
    x=fit(slice(None)); h=len(W)//2; u,v=fit(slice(0,h)),fit(slice(h,None))   # how sure: each half of the flight by itself
    L=Rr.from_rotvec([x[1],x[2],0]).as_matrix().T
    return L,'levelled %.2f %.2f deg (halves differ %.2f %.2f), scale %.3f, bias %s'%(*np.degrees(x[1:3]),*np.degrees(u[1:3]-v[1:3]),x[0],np.round(x[3:6],2))
L,lev=level(t,R,C); c0=C.mean(0); R,C=R@L.T,(C-c0)@L.T+c0; good=np.ones(len(t),bool); say=lev
if os.path.exists(d+'/fitbad/images.bin'):
    _,t2,R2,C2=get('fitbad'); L2,lv2=level(t2,R2,C2); R2,C2=R2@L2.T,(C2-C2.mean(0))@L2.T+C2.mean(0); e=C2-C; e-=np.median(e,0); n=np.linalg.norm(e,axis=1); good=n<.6
    say+='; wrong GPS moves it %.2f m (median) %.2f (90 %%), high %.2f, %.0f %% under 0.6'%(np.median(n),np.percentile(n,90),np.median(abs(e[:,2])),100*good.mean())
c=list(r.cameras.values())[0]; G0=np.loadtxt(d+'/gps.txt'); G0=G0[G0[:,13]>0]; w=(t+o>G0[0,0])&(t+o<G0[-1,0]); _,g=gfit2.interp_pose(G0,t[w]+o); dz=np.median(C[w,2]-g[:,2]); C[:,2]-=dz
np.savez(d+'/ref.npz',t=t+o,R=R,C=C,params=c.params,good=good)
X=np.array([q.xyz for q in r.points3D.values()]); ln=np.array([q.track.length() for q in r.points3D.values()]); er=np.array([q.error for q in r.points3D.values()]); X=(X-c0)@L.T+c0; X[:,2]-=dz
np.savez(d+'/pts.npz',X=X,n=ln,e=er); open(d+'/sync','w').write('%.4f'%o)
print('%s: %d pictures, %.2f px, clock moved %+.3f s, turns differ %.2f deg, %s'%(k,len(t),r.compute_mean_reprojection_error(),o-OFF,mis(o),say))
