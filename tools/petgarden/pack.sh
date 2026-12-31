#!/bin/bash
# pack.sh <build_pets.py's --out>   all client files in one archive for a test client, which mounts it above every other: <out>/petgarden.MPQ
# Its creature tables are those of the profile "all" (HD players, HD creatures). patch-W's would put the original heads under the HD faces.
# A release puts the same files where they belong: see README.md.
set -e
O=$1; rm -rf "$O/pack"; mkdir -p "$O/pack"
for d in client-W client-art client-A client client-all; do cp -r "$O/$d/." "$O/pack/"; done; rm -f "$O"/pack/*.png
P=plink; command -v plink > /dev/null || P="/c/Program Files/PuTTY/plink.exe"; T=brokilodeluxe@192.168.1.226; W='~/rts-check/petgarden-pack'
tar czf - -C "$O/pack" . | "$P" -agent -batch $T "rm -rf $W; mkdir -p $W/s; cd $W/s; tar xzf -; find . -type f -printf '%P\n' > ../files; xargs -d '\n' smpq -c -M 1 -q ../new.MPQ < ../files; ls -l ../new.MPQ"
"$P" -agent -batch $T "cat $W/new.MPQ; rm -rf $W" > "$O/petgarden.MPQ"; ls -l "$O/petgarden.MPQ"
