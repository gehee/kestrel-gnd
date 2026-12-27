# room.py: the made-up room (indoor settings), 4 dice: a gate put up 4 m ahead, how far it has moved after 5 s
import os,re,subprocess,numpy as np
from concurrent.futures import ThreadPoolExecutor
D=os.path.expanduser('~/Sandbox/ar-racing-analysis/ground-plane')
def go(a):
    p,s,e,d=a; v=dict(os.environ,IN='1',AR_PLANE=p,SEED=str(d)); 
    if e: v['P2']='1'
    o=subprocess.run([D+'/bin/ti','all',s,'0.5','4','28'],cwd=D+'/roomrun',env=v,capture_output=True,text=True).stdout
    m=re.search(r'([\d.]+) after 5.*tenth ([\d.]+), ([\d.]+).*height ([\d.]+)',o); return [float(m[i]) for i in (1,3,4)]
P=["0","1 0.02 0.02 0 0","1 0.1 0.03 0 0","1 0.3 0.03 0.005 0.0005","1 1 0.05 0.005 0.0005"]; W=[('0.5',0),('1',0),('0.5',1),('1',1)]
with ThreadPoolExecutor(5) as ex: R=dict(zip([(p,w) for p in P for w in W],[*map(lambda f:np.array([x.result() for x in f]).mean(0),[[ex.submit(go,(p,*w,d)) for d in range(1,5)] for p in P for w in W])]))
for p in P: print('%-26s'%p,'  '.join('%s %s: %.2f (%.2f) high %.2f'%('eights' if w[1] else 'round',w[0],*R[p,w]) for w in W))
