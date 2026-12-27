# cost.sh: the filter's time a picture, in turn, 5 times each: as it is (the build before), this build with the plane off, with it on
cd $(dirname $0); V=~/Sandbox/ar-racing-analysis/vision-study/venv/bin/python; D=~/Sandbox/ar-racing-analysis/ground-plane
for i in 1 2 3 4 5; do BINARY=score_base $V run.py c0 BG; $V run.py c1 BG; $V run.py c2 BG --plane 1 --plane-walk 0.005 --plane-lean 0.0005 --plane-m 1 --plane-far 0.05 --baro 6
 for c in c0 c1 c2; do sed -nE "s/.*fitting ([0-9.]+).*/$c \1/p" $D/out/${c}_[BG].err; sed -nE "s/.*pictures, ([0-9.]+) ms each, known.*/${c}all \1/p" $D/out/${c}_[BG].err; done; done | sort | awk '{a[$1]=a[$1]" "$2; if(!($1 in m)||$2<m[$1])m[$1]=$2; s[$1]+=$2; n[$1]++}END{for(k in a)print k, "least",m[k],"mean",s[k]/n[k]}' | sort
