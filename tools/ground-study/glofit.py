# glofit.py KEY: where the goggles' heading was wrong the path is found from the pictures alone (d24/vo3.py KEY glo), put on the GPS's by its shape -> fit/
import sys,os,shutil,numpy as np,pycolmap as p
from segs import D
sys.path.insert(0,os.path.expanduser('~/Sandbox/ar-racing-analysis/pose-audit')); import gfit2
k=sys.argv[1]; d=D+'/'+k; o=float(open(d+'/off').read()); r=max((p.Reconstruction(d+'/glo/'+m) for m in os.listdir(d+'/glo') if os.path.isdir(d+'/glo/'+m)),key=lambda r:r.num_reg_images())
T=np.loadtxt(d+'/gps.txt'); T=T[T[:,13]>0]; n=sorted(i.name for i in r.images.values() if i.has_pose); t=np.array([int(x[1:6])/10 for x in n])+o; ok=(t>T[0,0])&(t<T[-1,0]); _,g=gfit2.interp_pose(T,t[ok])
q=p.RANSACOptions(); q.max_error=4.; s=p.align_reconstruction_to_locations(r,[x for x,y in zip(n,ok) if y],g,10,q); r.transform(s)
C={i.name:i.projection_center() for i in r.images.values() if i.has_pose}; e=np.array([C[x] for x,y in zip(n,ok) if y])-g; print(k,'from the GPS %.2f m sideways %.2f high'%(np.sqrt((e[:,:2]**2).sum(1).mean()),e[:,2].std()))
for x in ('fit','fitbad'): shutil.rmtree(d+'/'+x,ignore_errors=True)
os.makedirs(d+'/fit'); r.write(d+'/fit')
