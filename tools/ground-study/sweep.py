# sweep.py KEYS NAME=args ...: runs each setting, then gndscore's ALL line for each
import sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np, run, gndscore
if __name__=='__main__':
    K=sys.argv[1]; Q=[a.split('=',1) for a in sys.argv[2:]]
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(5) as ex: list(ex.map(run.run,[(n,k,a.split(),'plane') for n,a in Q for k in K]))
    print(' '*16+' | '.join('%-13s'%gndscore.N[h] for h in gndscore.H))
    with ProcessPoolExecutor(6) as ex: F={(n,k):ex.submit(gndscore.score,k,n) for n,_ in Q for k in K}
    for n,a in Q: print('%-15s'%n,gndscore.line({h:np.concatenate([F[n,k].result()[h] for k in K]) for h in gndscore.H}),' ',a)
