# trust.py LABEL [KEYS]: when the plane could be stood on (run.py with --plane 1), its slope and how sure
import numpy as np,sys
from segs import D
for k in (sys.argv[2] if len(sys.argv)>2 else 'ABCDGHIJKLM'):
    P=np.array([[float(y) for y in x.split()[1:]] for x in open(D+'/out/%s_%s.dump'%(sys.argv[1],k)) if x[0]=='P'])
    t,ok=P[:,0]-P[0,0],P[:,15]>0; j=np.where(np.diff(ok.astype(int)))[0]; s=np.degrees(np.hypot(P[:,5],P[:,6])); h=P[:,4]-P[:,3]
    print(k,'%.0f s, trusted %.0f%%, changes at %s'%(t[-1],100*ok.mean(),[float(round(t[i],1)) for i in j][:16]),'slope %.1f..%.1f, sd %.2f'%(s[ok].min(),s[ok].max(),np.median(P[ok,7])) if ok.any() else '','over the ground %.0f, at most %.0f m'%(np.median(h),h.max()))
