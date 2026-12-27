# prodscore.sh NAME: build NAME (build.sh) with the plane on and off over the flights with a true path, and their scores
S=~/Sandbox/ar-racing-analysis/pose-audit/sfm/bin/python; N=$1; cd $(dirname $0); export BINARY=$N
for k in A B C D G H I K; do echo $k; done | xargs -P 6 -I{} sh -c "$S run.py ${N}_on {} --plane 1; $S run.py ${N}_off {}"
$S gndscore.py ABCDGH ${N}_off ${N}_on | grep -v '^[^ ]* *[A-Z]  '; $S gndscore.py IK ${N}_off ${N}_on | tail -n +2
