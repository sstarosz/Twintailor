# all.sh before|after [scenes...]   six at a time
cd "$(dirname "$0")"; w=$1; shift; [ $# = 0 ] && set -- $(./record-$w.exe list | tr -d '\r')
printf '%s\n' "$@" | xargs -P 6 -I{} timeout 280 ./record-$w.exe {} $w ../data > ../data/$w.txt; sort ../data/$w.txt
