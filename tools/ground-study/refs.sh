# refs.sh KEY...: the true path of each stretch (structure from motion, held loosely to the GPS). Half an hour a minute of flight.
P=~/Sandbox/ar-racing-analysis/pose-audit; D=~/Sandbox/ar-racing-analysis/ground-plane; H=$(cd $(dirname $0); pwd); cd $H
for k in "$@"; do o=$(cat $D/$k/off)
 TH=${TH:-7} $P/sfm/bin/python $P/d24/vo2.py $D/$k $D/$k/gps.txt $o > $D/$k/m2.log 2>&1
 TH=4 $P/sfm/bin/python $P/d24/fit.py $D/$k $D/$k/gps.txt $o 4 fit > $D/$k/fit.log 2>&1 &
 a=$!; sleep 15; TH=4 $P/sfm/bin/python $P/d24/fit.py $D/$k $D/$k/bad.txt $o 4 fitbad > $D/$k/fitbad.log 2>&1; wait $a
 $P/sfm/bin/python ref.py $k > $D/$k/ref.log 2>&1; echo "$(date +%T) $(tail -1 $D/$k/ref.log)"; done
