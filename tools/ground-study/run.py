# run.py LABEL KEYS [ar_score's arguments]: the tracker over the flights, 4 at a time -> D/out/LABEL_KEY.txt (+ .dump, .err). BINARY=name picks another build.
import sys,os,subprocess
from concurrent.futures import ThreadPoolExecutor
from segs import SEG,D,D24,BIN
S24={'A':('145623',232.0976,354.7319),'B':('145623',378.2917,485.1330),'C':('184411',169.4670,234.4690),'D':('184411',261.9678,318.3607),'E':('184411',421.8602,512.0130),'F':('201343',80.1754,136.4669),'G':('201343',186.5278,269.7184),'H':('201343',288.1698,346.8606)}
import re
def run(a):
    label,k,args,binary=a; os.makedirs(D+'/out',exist_ok=True); o=D+'/out/%s_%s'%(label,k)
    if k in S24:
        s,x,y=S24[k]; m=re.search(r'starts ([0-9.-]+) s after',open(D24+'/%s/ref.log'%k).read()); t0=x+float(m.group(1))-.040; kar=D24+'/k_%s.kar'%s; raw=D24+'/%s/%s.raw'%(k,k); tilt=14.4
    else:
        s=SEG[k]; x,y,kar,raw,tilt=s['from'],s['to'],s['kar'],D+'/%s/%s.raw'%(k,k),s['tilt']; q=D+'/%s/sync'%k; t0=float(open(q if os.path.exists(q) else D+'/%s/off'%k).read())
    c=[BIN+'/'+binary,'--kar',kar,'--eye','one','--t0','%.4f'%t0,'--fps','50','--from',str(x),'--until',str(y),'--fov','127','--tilt',str(tilt)]+args
    if '--plane' in args: c+=['--dump',o+'.dump']
    if '--seat' in args: c+=['--seats',o+'.seats']
    subprocess.run(c,stdin=open(raw,'rb'),stdout=open(o+'.txt','w'),stderr=open(o+'.err','w'))
def go(label,keys,args=[],binary=None,n=4):
    with ThreadPoolExecutor(n) as ex: list(ex.map(run,[(label,k,args,binary or os.environ.get('BINARY','plane')) for k in keys]))
if __name__=='__main__': go(sys.argv[1],sys.argv[2],sys.argv[3:])
