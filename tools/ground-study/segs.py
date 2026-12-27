import os
D=os.path.expanduser('~/Sandbox/ar-racing-analysis/ground-plane'); BIN=D+'/bin'; F=os.path.expanduser('~/Sandbox/fpvOS_flight_data/flights/')
D24=os.path.expanduser('~/Sandbox/ar-racing-analysis/pose-audit/d24')
a={'kar':F+'2026-12-26_1853/ar/20261226-185335.kar','ses':'185335','mp4':F+'2026-12-26_1853/dvr/fpvOS_20261226_185345.mp4','vid0':78.341,'tilt':10.5,'boxes':[(310,30,645,114),(0,0,235,34)]}
b={'kar':F+'2026-12-26_2048/ar/20261226-154905.kar','ses':'154905','tilt':10.5,'boxes':[(310,30,645,114),(0,44,165,195),(0,0,235,34)]}
m1={'mp4':F+'2026-12-26_2048/dvr/fpvOS_20261226_154913.mp4','vid0':113.562}; m2={'mp4':F+'2026-12-26_2048/dvr/fpvOS_20261226_155014.mp4','vid0':175.226}
SEG={'I':dict(a,**{'from':162.4503,'to':246.9212}),'J':dict(a,**{'from':301.9728,'to':352.7548}),'K':dict(a,**{'from':380.6554,'to':442.7942}),
     'L':dict(b,**m1,**{'from':113.4493,'to':156.4414}),'M':dict(b,**m2,**{'from':175.1628,'to':294.8044})}
