# prep.py KEY: one armed stretch of a recorded flight made ready, outside the repo (it holds what the GPS said).
# -> D/KEY/KEY.raw (480x270 grey, 50/s, lowest bit 1 = world), img/ + mask/ (every 5th picture), gps.txt, bad.txt; D/n_SES.npz
import sys,os,subprocess,numpy as np,cv2,math
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0,os.path.expanduser('~/Sandbox/ar-racing-analysis/pose-audit/d24')); from mask import world
from segs import SEG,D,BIN
cv2.setNumThreads(1)
def one(a):
    b,n,out,boxes=a; im=np.frombuffer(b,np.uint8).reshape(540,960,3); m=world(im)
    for x0,y0,x1,y1 in boxes: m[y0:y1,x0:x1]=0
    # the signal map's grey dots (put up where the goggles thought they were): small pale spots
    g=im.min(2); th=cv2.morphologyEx(g,cv2.MORPH_TOPHAT,cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(11,11))); sat=im.max(2).astype(int)-g
    spot=((th>22)&(sat<45)).astype(np.uint8); c,l,st,_=cv2.connectedComponentsWithStats(spot); keep=np.zeros(c,np.uint8)
    keep[1:]=(st[1:,2]<=11)&(st[1:,3]<=11)&(st[1:,4]>=3)&(st[1:,4]>=.5*st[1:,2]*st[1:,3]); m[cv2.dilate(keep[l],np.ones((7,7),np.uint8))>0]=0
    if n%5==0: cv2.imwrite(out+'/img/f%05d.jpg'%(n//5),im,[cv2.IMWRITE_JPEG_QUALITY,95]); cv2.imwrite(out+'/mask/f%05d.jpg.png'%(n//5),m)
    s=cv2.erode(m,np.ones((3,3),np.uint8))[::2,::2]>0; g=cv2.cvtColor(cv2.resize(im,(480,270),interpolation=cv2.INTER_AREA),cv2.COLOR_BGR2GRAY)
    return ((g&0xFE)|s).astype(np.uint8).tobytes()
def nz(ses,kar):
    o=D+'/n_%s.npz'%ses
    if os.path.exists(o): return
    G=[];S=[]
    for l in open(kar):
        if l[:2]=='G ': G.append([float(x) for x in l.split()[1:6]])
        elif l[:2]=='S ':
            p=l.split()
            if p[2]=='102' and len(p[3])>=24: h=bytes.fromhex(p[3]); S.append([float(p[1])]+list(np.frombuffer(h[:12],'<i2')))
    np.savez(o,G=np.array(G),S102=np.array(S,float))
def gps(k):
    s=SEG[k]; out=D+'/'+k; a,b=s['from'],s['to']
    subprocess.run([BIN+'/score_base','--kar',s['kar'],'--eye','gps','--t0',str(a),'--from',str(a),'--until',str(b),'--tilt',str(s['tilt'])],stdin=subprocess.DEVNULL,stdout=open(out+'/gps.txt','w'))
    with open(out+'/bad.txt','w') as f:
        for l in open(out+'/gps.txt'):
            q=l.split(); t=float(q[0]); q[5]='%.3f'%(float(q[5])+1.5*math.sin(t/1.1)); q[6]='%.3f'%(float(q[6])+1.5*math.cos(t/1.4)); q[7]='%.3f'%(float(q[7])+1.5*math.sin(t/1.7)); f.write(' '.join(q)+'\n')
if __name__=='__main__':
    if sys.argv[1]=='gps': gps(sys.argv[2]); sys.exit()
    k=sys.argv[1]; s=SEG[k]; out=D+'/'+k; os.makedirs(out+'/img',exist_ok=True); os.makedirs(out+'/mask',exist_ok=True); nz(s['ses'],s['kar'])
    a,b=s['from'],s['to']; ss=max(0,round((a-s['vid0'])*50)/50)
    p=subprocess.Popen(['ffmpeg','-nostdin','-v','error','-ss','%.3f'%ss,'-t','%.3f'%(b-s['vid0']-ss),'-i',s['mp4'],'-vf','scale=960:540:flags=area','-f','rawvideo','-pix_fmt','bgr24','-'],stdout=subprocess.PIPE)
    n=0
    with ProcessPoolExecutor(int(os.environ.get('NP','2'))) as ex, open(out+'/%s.raw'%k,'wb') as f:
        end=False
        while not end:
            B=[]
            for _ in range(160):
                x=p.stdout.read(960*540*3)
                if len(x)<960*540*3: end=True; break
                B.append((x,n,out,s['boxes'])); n+=1
            for r in ex.map(one,B,chunksize=8): f.write(r)
    open(out+'/off','w').write('%.4f'%(s['vid0']+ss))
    gps(k)
    print(k,n,'pictures from',s['vid0']+ss)
