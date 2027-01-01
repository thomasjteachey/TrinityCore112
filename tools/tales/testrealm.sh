#!/bin/bash
# The private test realm of the War for Tanaris redesign: a copy of CenturionDev that players cannot see. It has a login server of
# its own (port 3735) that knows two accounts, the QA client's and the automation one, and listens on the server's loopback only;
# rts.sh on the PC reaches it through an SSH tunnel. Everything it writes is its own; CenturionDev is only read. Run as brokilodeluxe.
# Made after centurion/eternity's testrealm.sh.
#
#   testrealm.sh new                create + world + chars
#   testrealm.sh create             the tree, the settings and the login database (keeps a worldserver installed by build.sh)
#   testrealm.sh world | chars      the world or character database, copied fresh from CenturionDev
#   testrealm.sh start | stop | status
#   testrealm.sh cmd '.server info'
#   testrealm.sh sql world|characters    runs SQL from stdin on the TEST database
set -Eeuo pipefail
export LC_ALL=C
N=''
S=$HOME/wow/servers/tc-centuriondev
T=$HOME/wow/servers/tc-talestest
DB=talestest
MYC=$HOME/itemforge/my.cnf
ACCOUNT=440
WPORT=8113; SPORT=7913; APORT=3745
M() { mysql --defaults-file="$MYC" "$@"; }
say() { echo "$(date '+%T') $*"; }
trap 'say "FAILED at line $LINENO"' ERR
pid() { for p in $(pgrep -x "$1" || true); do [ "$(readlink -f /proc/$p/exe 2>/dev/null | sed 's/ (deleted)$//')" = "$T/bin/$1" ] && echo "$p"; done; return 0; }
grant() {  # the realm's account may use this test database; same way as clone_dbs.sh does it for Eternity's own
  local C=$HOME/wow/tools/dbcgen/dbcgen.conf U ip; ip=$(hostname -I | awk '{print $1}')
  case "$1" in talestest_*) ;; *) echo "not a test database: $1"; exit 1;; esac
  U=$(awk -F= '/^\[mysql\]/{f=1} f&&/^ *user/{print $2;exit}' "$C" | tr -d ' \r')
  MYSQL_PWD="$(awk -F= '/^\[mysql\]/{f=1} f&&/^ *password/{sub(/^ */,"",$2);print $2;exit}' "$C" | tr -d '\r' | sed 's/ *$//')" mysql -h "$ip" -u "$U" -e "GRANT ALL PRIVILEGES ON \`$1\`.* TO 'trinity'@'%'"
}
fresh() { M -e "DROP DATABASE IF EXISTS \`$1\`; CREATE DATABASE \`$1\` DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci"; grant "$1"; }
OPT=(--defaults-file="$MYC" --single-transaction --quick --skip-lock-tables --skip-comments --hex-blob --no-tablespaces --set-gtid-purged=OFF)

case "${1:-}" in create|world|chars) renice -n 15 $$ > /dev/null; exec 9> "$HOME/wow/tools/tanaris-setup/copy.lock"; flock 9;; esac     # one copy at a time: players are on this server

case "${1:-}" in
new) for c in create world chars; do "$0" $c; done;;
create)
  [ -z "$(pid worldserver)" ] || { echo "stop it first"; exit 1; }
  mkdir -p "$T"/{bin,etc,logs}
  [ -f "$T/bin/worldserver" ] || cp -p "$S/bin/worldserver" "$T/bin/worldserver"
  cp -p "$S/bin/authserver" "$T/bin/authserver.new" && mv "$T/bin/authserver.new" "$T/bin/authserver"
  if [ ! -d "$T/data" ]; then
    # hard links, no space used; replace a file here only by moving a new one over it, never by writing into it
    mkdir "$T/data"; for d in Cameras dbc doublejump maps vmaps mmaps; do cp -al "$S/data/$d" "$T/data/$d"; done
  fi
  cp -p "$S"/etc/*.conf "$S"/etc/*.dist "$T/etc/"; sed -i "s#$S/#$T/#g" "$T"/etc/*.conf
  sed -i -E "s#^(LoginDatabaseInfo *= *\"([^;]*;){4})[^\"]*#\\1${DB}_auth#; s#^(WorldDatabaseInfo *= *\"([^;]*;){4})[^\"]*#\\1${DB}_world#; s#^(CharacterDatabaseInfo *= *\"([^;]*;){4})[^\"]*#\\1${DB}_characters#
    s#$S/#$T/#g; s#^WorldServerPort *=.*#WorldServerPort = $WPORT#; s#^BindIP *=.*#BindIP = "127.0.0.1"#; s#^SOAP.Port *=.*#SOAP.Port = $SPORT#; s#^MapUpdate.Threads *=.*#MapUpdate.Threads = 2#; s#^Motd *=.*#Motd = \"Tales test realm\"#" "$T/etc/worldserver.conf"
  grep -qE "^(Login|World|Character)DatabaseInfo.*(legionnaireauth|centuriondevworld|centuriondevcharacters)\"" "$T/etc/worldserver.conf" && { echo "settings still name a live database"; exit 1; }
  grep -vhE "^ *#" "$T"/etc/*.conf | grep -q "tc-centuriondev/" && { echo "settings still name the live tree"; exit 1; }
  cp "$T/etc/authserver.conf.dist" "$T/etc/authserver.conf"
  LOGIN=$(grep -E '^LoginDatabaseInfo' "$T/etc/worldserver.conf")
  sed -i -E "s#^RealmServerPort *=.*#RealmServerPort = $APORT#; s#^BindIP *=.*#BindIP = "127.0.0.1"#; s#^LogsDir *=.*#LogsDir = \"$T/logs\"#; s#^Updates.EnableDatabases *=.*#Updates.EnableDatabases = 0#; /^LoginDatabaseInfo/d" "$T/etc/authserver.conf"
  echo "$LOGIN" >> "$T/etc/authserver.conf"; chmod 600 "$T"/etc/*server.conf
  fresh ${DB}_auth
  mysqldump "${OPT[@]}" --no-data legionnaireauth account account_access account_banned account_muted autobroadcast build_auth_key build_executable_hash build_info ip_banned logs logs_ip_actions rbac_account_permissions rbac_default_permissions rbac_linked_permissions rbac_permissions realmcharacters realmlist secret_digest updates updates_include uptime | M ${DB}_auth
  mysqldump "${OPT[@]}" --no-create-info legionnaireauth build_auth_key build_executable_hash build_info rbac_default_permissions rbac_linked_permissions rbac_permissions secret_digest | M ${DB}_auth
  mysqldump "${OPT[@]}" --no-create-info --where="id=$ACCOUNT OR username='CLAUDEOPS' OR id IN (76,77,78,79)" legionnaireauth account | M ${DB}_auth
  M ${DB}_auth -e "INSERT INTO account_access (AccountID, SecurityLevel, RealmID, Comment) SELECT id, 3, -1, 'test realm' FROM account;
    INSERT INTO realmlist SELECT * FROM legionnaireauth.realmlist WHERE id=8;
    UPDATE realmlist SET name='CenturionDev', address='127.0.0.1', localAddress='127.0.0.1', port=$WPORT, flag=0"
  say "created $T";;
world)
  [ -z "$(pid worldserver)" ] || { echo "stop it first"; exit 1; }
  fresh ${DB}_world
  skip=$(M -N -e "SELECT CONCAT('--ignore-table=centuriondevworld.', table_name) FROM information_schema.tables WHERE table_schema='centuriondevworld' AND (table_name LIKE '%\\_bak\\_%' OR table_name LIKE '%\\_backup\\_%' OR table_name LIKE '%\\_locale')")
  mysqldump "${OPT[@]}" --routines $skip centuriondevworld | DB=$DB perl -pe 's/\bcenturiondevworld\b/$ENV{DB}_world/g if /^(CREATE|\/\*!)/' | M --default-character-set=utf8mb4 ${DB}_world
  for t in $(M -N -e "SELECT table_name FROM information_schema.tables WHERE table_schema='centuriondevworld' AND table_name LIKE '%\\_locale'"); do M -e "CREATE TABLE ${DB}_world.$t LIKE centuriondevworld.$t"; done
  say "world: $(M -N -e "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema='${DB}_world'") tables";;
chars)
  [ -z "$(pid worldserver)" ] || { echo "stop it first"; exit 1; }
  fresh ${DB}_characters
  mysqldump "${OPT[@]}" --routines centuriondevcharacters | DB=$DB perl -pe 's/\bcenturiondevcharacters\b/$ENV{DB}_characters/g if /^(CREATE|\/\*!)/' | M --default-character-set=utf8mb4 ${DB}_characters
  M ${DB}_characters -e "UPDATE characters SET online=0"
  say "characters copied";;
start)
  [ -z "$(pid worldserver)" ] || { echo "already running"; exit 0; }
  end=$((SECONDS + ${2:-0}))
  while o=$(for p in $(pgrep -x worldserver || true); do readlink /proc/$p/cwd; done | grep -oE "tc-(rtstest|balintest|talestest|eternitytest[a-z_0-9]*)" | head -1 || true); [ -n "$o" ]; do
    [ $SECONDS -lt $end ] || { echo "busy: $o is running (one test realm at a time)"; exit 3; }; sleep 5
  done
  for p in $(pgrep -x authserver || true); do case "$(readlink /proc/$p/exe)" in *"/tc-talestest"*) [ "$(pid authserver)" = "$p" ] || kill "$p";; esac; done; sleep 1     # another copy's login server, left over
  [ "$(free -m | awk '/^Mem/{print $7}')" -gt 4000 ] || { echo "less than 4 GB free on the server"; exit 1; }
  cd "$T/bin"
  if [ -z "$(pid authserver)" ]; then setsid nohup nice -n 5 "$T/bin/authserver" -c "$T/etc/authserver.conf" < /dev/null > "$T/logs/auth.out" 2>&1 & fi
  : > "$T/logs/boot.out"
  setsid nohup nice -n 5 "$T/bin/worldserver" -c "$T/etc/worldserver.conf" < /dev/null > "$T/logs/boot.out" 2>&1 &
  for i in $(seq 1 55); do
    sleep 2
    [ -n "$(pid worldserver)" ] || { say "the realm stopped while starting:"; tail -15 "$T/logs/boot.out"; exit 1; }
    if ss -ltn | grep -q ":$WPORT "; then say "up after $((i*2)) s, login port $APORT $(ss -ltn | grep -q ":$APORT " && echo open || echo CLOSED)"; exit 0; fi
  done
  say "still loading"; tail -3 "$T/logs/boot.out";;
stop)
  for n in worldserver authserver; do for p in $(pid $n); do kill "$p"; done; done
  for i in $(seq 1 25); do [ -z "$(pid worldserver)$(pid authserver)" ] && { say stopped; exit 0; }; sleep 1; done
  for n in worldserver authserver; do for p in $(pid $n); do kill -9 "$p"; done; done; say "stopped by force";;
status)
  say "realm: $(pid worldserver || true) login: $(pid authserver || true)"; M -t -e "SELECT table_schema, COUNT(*) tables, ROUND(SUM(data_length+index_length)/1048576) mb FROM information_schema.tables WHERE table_schema LIKE 'talestest%' GROUP BY 1";;
sql) case "${2:-}" in world|characters) M --default-character-set=utf8mb4 "${DB}_$2";; *) echo "sql world | sql characters"; exit 1;; esac;;
cmd)
  shift; X=$(printf '%s' "$*" | sed 's/&/\&amp;/g; s/</\&lt;/g; s/>/\&gt;/g; s/"/\&quot;/g')
  # the automation account of soapcmd.sh, which this realm's login database knows too; the password goes in through a config on stdin
  printf 'user = "CLAUDEOPS:%s"\n' "$(cat "$HOME/wow/bin/.claudeops_soap")" | curl -s -m 30 -K - -H 'Content-Type: application/xml; charset=utf-8' "http://127.0.0.1:$SPORT/" --data-binary "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://schemas.xmlsoap.org/soap/envelope/\" xmlns:ns1=\"urn:TC\"><SOAP-ENV:Body><ns1:executeCommand><command>$X</command></ns1:executeCommand></SOAP-ENV:Body></SOAP-ENV:Envelope>" | sed -E 's/<[^>]*>//g; s/&#xD;//g; s/&lt;/</g; s/&gt;/>/g';;
*) sed -n 2,14p "$0"; exit 1;;
esac
