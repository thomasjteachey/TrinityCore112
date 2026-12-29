# What the drives of this folder's client tests share (rts-qa.ps1 -Drive): the server's side of a match with the tech tree, in step with the
# client by the screenshots it has taken. $1 of the drive is its log.
WHO=Madosprobe; LOG=$1; : > "$LOG"; SHOTS=/c/Projects/Gamedev/wow/clients/$RTS_CLIENT/Screenshots
gm() { $RTS_CMD "$1" 2>&1 | sed 's/&#xD;//; /^<?xml/d; /^$/d'; }
say() { echo "[$(date +%T)] > $1" >> "$LOG"; gm "$1" | tee -a "$LOG"; }
shots() { for i in $(seq 1 150); do [ "$(find "$SHOTS" -name '*.tga' -newer "$LOG.start" 2>/dev/null | wc -l)" -ge "$1" ] && return; sleep 1; done; echo "NO SHOT $1" >> "$LOG"; }
start() {
    until [ "$(powershell -NoProfile -c "[int]@(Get-Process WowClient64 -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*$RTS_CLIENT*' }).Count" | tr -d '\r')" -ge 1 ]; do sleep 3; done
    touch "$LOG.start"
    for i in $(seq 1 300); do out=$(gm "rts start $WHO tree"); [ "$out" = "$last" ] || echo "[$(date +%T)] $out" >> "$LOG"; last=$out; case "$out" in *"started for"*) break;; esac; sleep 3; done
    for i in $(seq 1 60); do gm "rts state $WHO" | grep -q "status 3" && break; sleep 1; done
    say "reload game_tele"; }
at=0
place() {   # the first spot round the sand where it may stand
    for yards in 48 60 75 95 115 135; do for turn in 0 40 80 120 160 200 240 280 320; do
        case "$(say "rts build $WHO $1 $yards $(( (at + turn) % 360 ))")" in *Built*) at=$(( (at + turn + 40) % 360 )); return;; esac
    done; done; echo "NOWHERE for $1" >> "$LOG"; }
flat() { say "tele name $WHO TrtFlat" > /dev/null; sleep 2; }
