#!/bin/bash
# one system at a time; before each, wait (max 30 min) for 45 s with load < 4 and no other emulators
B=$(cd "$(dirname "$0")" && pwd); mkdir -p $B/out; L=$B/out/final2.log
quietwait() {
  end=$((SECONDS + 1800)); quiet=0
  while [ $SECONDS -lt $end ]; do
    others=$(pgrep -f "fs-uae" | while read p; do grep -q "Amiga/farm/\(bt\|cp\|ex\)[0-9]" /proc/$p/cmdline 2>/dev/null || echo $p; done | wc -l)
    l=$(cut -d' ' -f1 /proc/loadavg)
    if [ "$others" -eq 0 ] && awk "BEGIN{exit !($l < 4)}"; then quiet=$((quiet + 5)); else quiet=0; fi
    [ $quiet -ge 45 ] && break
    sleep 5
  done
  echo "GO $1 $(date +%T) load $(cat /proc/loadavg) quiet=$quiet" >> $L
}
cd ~
for s in 32-wb 32-zorro 39-wb 39-zorro caf-wb caf-magellan caf-zorro; do quietwait boot-$s; N=5 PAR=1 python3 $B/boot.py $s >> $L 2>&1; done
for s in 32-wb 32-zorro 39-wb 39-zorro caf-wb caf-magellan caf-zorro; do quietwait copy-$s; REPS=5 PAR=1 python3 $B/cpbench.py $s >> $L 2>&1; done
echo "ALL DONE $(date +%T) load $(cat /proc/loadavg)" >> $L
