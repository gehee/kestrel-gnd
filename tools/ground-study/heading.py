# heading.py KEY: gps.txt with the way it looks turned to the way it goes (flown nose first), where the goggles' own north was wrong -> gpsh.txt, to begin the true path from
import sys,numpy as np
from segs import D
from scipy.ndimage import median_filter
A=np.loadtxt(D+'/%s/gps.txt'%sys.argv[1]); w,x,y,z=A[:,1:5].T; f=np.arctan2(2*(y*z-w*x),2*(x*z+w*y)); v=np.hypot(A[:,8],A[:,9]); ok=v>3; e=np.angle(np.exp(1j*(np.arctan2(A[:,9],A[:,8])-f)))
i=np.where(ok)[0]; u=np.unwrap(np.angle(np.exp(1j*e[i]))); u=median_filter(u,301,mode='nearest'); d=np.interp(np.arange(len(A)),i,u); d[abs(d)<np.radians(25)]=0
c,s=np.cos(d/2),np.sin(d/2); A[:,1:5]=np.c_[c*w-s*z,c*x-s*y,c*y+s*x,c*z+s*w]; np.savetxt(D+'/%s/gpsh.txt'%sys.argv[1],A,fmt='%.6f'); print('turned by up to %.0f deg'%np.degrees(abs(d).max()))
