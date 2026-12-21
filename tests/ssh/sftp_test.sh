#!/bin/sh
# sftp_test.sh PDA-SIM — File Transfer (apps/transfer) against a real OpenSSH server with SFTP
# on this machine (docs/transfer.md "Testing"). Starts its own sshd on a free local port (key
# logins only, as any user can run it; SFTP by internal-sftp), puts a key and a site into the
# simulated device, then drives the simulator:
#   connect (trust the key), list the home folder; download a file and a folder with its
#   contents; upload a file and a folder; make a folder on the computer, rename it, delete
#   it; a second connection asks nothing. Then the files are compared byte for byte.
# Skipped (77) without sshd/ssh-keygen. Only 127.0.0.1 is used. SFTP_TEST_KEEP=1 keeps the
# folder (screenshots in it).
set -eu
SIM=$1
command -v ssh-keygen >/dev/null 2>&1 || exit 77
SSHD=$(command -v sshd 2>/dev/null || echo /usr/sbin/sshd)
[ -x "$SSHD" ] || exit 77

T=$(mktemp -d)
cleanup() {
    [ -f "$T/sshd.pid" ] && kill "$(cat "$T/sshd.pid")" 2>/dev/null || true
    [ -n "${SFTP_TEST_KEEP:-}" ] || rm -rf "$T"
}
trap cleanup EXIT INT TERM

PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
USER_NAME=$(id -un)
ssh-keygen -q -t ecdsa -b 256 -N "" -f "$T/host_key"
cat > "$T/sshd_config" <<CFG
Port $PORT
ListenAddress 127.0.0.1
HostKey $T/host_key
PidFile $T/sshd.pid
AuthorizedKeysFile $T/authorized_keys
StrictModes no
UsePAM no
PasswordAuthentication no
KbdInteractiveAuthentication no
PubkeyAuthentication yes
Subsystem sftp internal-sftp
LogLevel ${SSHD_LOG:-INFO}
CFG
if "$SSHD" -t -f "$T/sshd_config" -o PerSourcePenalties=no 2>/dev/null; then
    echo "PerSourcePenalties no" >> "$T/sshd_config"
fi
"$SSHD" -t -f "$T/sshd_config" || { echo "sftp_test: sshd refuses the configuration" >&2; exit 1; }
"$SSHD" -f "$T/sshd_config" -E "$T/sshd.log" || { cat "$T/sshd.log" >&2; exit 1; }

# The device: a key (as Terminal > SSH Keys imports one), a site starting in the test folder
D=$T/data
R=$T/remote
mkdir -p "$D/flash/ssh/keys" "$D/sd/updir/inner" "$R/docs/deep"
ssh-keygen -q -t rsa -b 2048 -m PEM -N "" -C k1 -f "$D/flash/ssh/keys/k1"
cat "$D/flash/ssh/keys/k1.pub" > "$T/authorized_keys"
cat > "$D/flash/transfer.json" <<J
{"sites":[{"name":"Desk","host":"127.0.0.1","port":$PORT,"user":"$USER_NAME","key":"k1","folder":"$R"}]}
J
# the computer's files, and the card's
printf 'hello from the computer\n' > "$R/hello.txt"
head -c 300000 /dev/urandom > "$R/docs/big.bin"
printf 'a\n' > "$R/docs/a.txt"
printf 'deep\n' > "$R/docs/deep/d.txt"
head -c 200000 /dev/urandom > "$D/sd/upme.bin"
printf 'x\n' > "$D/sd/updir/x.txt"
printf 'y\n' > "$D/sd/updir/inner/y.txt"

S=$T/shots
mkdir -p "$S"
# Rows of the lists are 16 pixels from y 73 (the first's middle 81); a row's menu opens under it.
cat > "$T/one.txt" <<S
wifi join HomeNet secret123
app transfer
wait 100
tap 197 26
realwait 2000
screenshot $S/01_trust.png
tap 25 220
realwait 2000
screenshot $S/02_listed.png
tap 60 97
wait 20
tap 69 230
realwait 2000
down 60 81
wait 700
up 60 81
wait 20
screenshot $S/03_rowmenu.png
tap 80 100
realwait 3000
tap 200 44
wait 50
screenshot $S/04_queue.png
tap 41 44
wait 50
screenshot $S/05_card.png
tap 60 145
wait 20
tap 69 230
realwait 3000
down 60 113
wait 700
up 60 113
wait 20
tap 80 132
realwait 3000
tap 120 44
realwait 1000
screenshot $S/06_uploaded.png
down 60 129
wait 700
up 60 129
wait 20
tap 80 196
wait 50
type made\n
realwait 1500
screenshot $S/07_made.png
down 60 97
wait 700
up 60 97
wait 20
tap 80 132
wait 50
type \b\b\b\brenamed\n
realwait 1500
screenshot $S/08_renamed.png
down 60 97
wait 700
up 60 97
wait 20
tap 80 148
wait 50
screenshot $S/09_delete.png
tap 25 220
realwait 1500
screenshot $S/10_deleted.png
tap 197 26
wait 50
tap 197 26
realwait 2500
screenshot $S/11_again.png
S
"$SIM" --headless --script "$T/one.txt" --panel jdi027 --out-dir "$T" --data-dir "$D" > "$T/sim.log" 2>&1 ||
    { tail -40 "$T/sim.log"; exit 1; }

fail() { echo "sftp_test: $*"; tail -30 "$T/sim.log"; exit 1; }
same() { cmp -s "$1" "$2" || fail "$2 differs from $1"; }
# downloads, a folder with what is in it
same "$R/hello.txt" "$D/sd/hello.txt"
same "$R/docs/big.bin" "$D/sd/docs/big.bin"
same "$R/docs/a.txt" "$D/sd/docs/a.txt"
same "$R/docs/deep/d.txt" "$D/sd/docs/deep/d.txt"
# uploads
same "$D/sd/upme.bin" "$R/upme.bin"
same "$D/sd/updir/x.txt" "$R/updir/x.txt"
same "$D/sd/updir/inner/y.txt" "$R/updir/inner/y.txt"
# no half files; the folder made, renamed and deleted is gone
[ -z "$(find "$D/sd" -name '*.part')" ] || fail "a .part file was left"
[ ! -e "$R/made" ] && [ ! -e "$R/renamed" ] || fail "the new folder is still there"
# the key was kept, and the second connection asked nothing (it listed the folder again)
grep -q "^127.0.0.1 $PORT SHA256:" "$D/flash/ssh/known_hosts" || fail "the computer's key was not saved"
N=$(grep -c "xfer: job 1 (1) ended: 0" "$T/sim.log" || true)
[ "$N" -eq 2 ] || fail "connections that reached the home folder: $N (want 2)"
echo "sftp_test: ok"
