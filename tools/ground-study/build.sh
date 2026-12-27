# build.sh NAME [flags]: tools/ar_score of this tree as D/bin/NAME (also t_* tests with TESTS=1), 6 files at a time
R=$(cd $(dirname $0)/../..; pwd); B=~/Sandbox/ar-racing-analysis/ground-plane/bin; N=$1; shift; O=$B/o_$N; mkdir -p $O; cd $R
S="$(ls ar/*.cpp) $(ls motion/*.cpp | grep -v 'imu\|trick')"
for f in $S; do o=$O/$(basename $f).o; if [ ! -e $o ] || [ $f -nt $o ] || [ -n "$(find ar motion -name '*.hpp' -newer $o | head -1)" ]; then echo $f; fi; done | xargs -P 6 -I{} sh -c "c++ -std=c++17 -O3 $* -I. -c -o $O/\$(basename {}).o {}" || exit 1
c++ -std=c++17 -O3 "$@" -I. -o $B/$N tools/ar_score.cpp $O/*.o && c++ -std=c++17 -O3 "$@" -I. -o $B/${N}_vio tools/ar_vio.cpp $O/*.o
[ -z "$TESTS" ] || for t in ar_plane ar_vio ar_together ar_indoor ar_ground; do echo $t; done | xargs -P 4 -I{} sh -c "c++ -std=c++17 -O3 $* -I. -o $B/t_${N}_{} tools/test/{}_test.cpp $O/*.o"
