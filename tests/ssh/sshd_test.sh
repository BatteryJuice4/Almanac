#!/bin/sh
# sshd_test.sh PDA-SIM — the Terminal's SSH against a real OpenSSH server on this machine
# (docs/terminal.md "Testing"). Starts its own sshd on a free local port (key logins only,
# as any user can run it), then drives the simulator:
#   1. SSH Keys: make a key on the device (New) and import an RSA PEM key from the card;
#      add a host that uses the new key.
#   2. (its public half goes into authorized_keys) connect: trust the host key, run a
#      command, log out; switch the host to the imported key and connect again (no
#      question this time). The first session also sits idle twice for 61 s: sshd must
#      see keepalives.
# Skipped (77) without sshd/ssh-keygen. Only 127.0.0.1 is used.
set -eu
SIM=$1
command -v ssh-keygen >/dev/null 2>&1 || exit 77
SSHD=$(command -v sshd 2>/dev/null || echo /usr/sbin/sshd)
[ -x "$SSHD" ] || exit 77

T=$(mktemp -d)
cleanup() {
    [ -f "$T/sshd.pid" ] && kill "$(cat "$T/sshd.pid")" 2>/dev/null || true
    [ -n "${SSH_TEST_KEEP:-}" ] || rm -rf "$T"
}
trap cleanup EXIT INT TERM

PORT=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
USER_NAME=$(id -un)
ssh-keygen -q -t ecdsa -b 256 -N "" -f "$T/host_key"
: > "$T/authorized_keys"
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
LogLevel ${SSHD_LOG:-DEBUG1}
CFG
# Newer OpenSSH (9.8+) slows down a client after failed logins; turn that off where the
# option exists (older sshd, e.g. Ubuntu 24.04's 9.6, refuses unknown options).
if "$SSHD" -t -f "$T/sshd_config" -o PerSourcePenalties=no 2>/dev/null; then
    echo "PerSourcePenalties no" >> "$T/sshd_config"
fi
if ! "$SSHD" -t -f "$T/sshd_config"; then
    echo "sshd_test: sshd refuses the configuration (above)" >&2
    exit 1
fi
"$SSHD" -f "$T/sshd_config" -E "$T/sshd.log" || { cat "$T/sshd.log" >&2; exit 1; }
D=$T/data
mkdir -p "$D/sd/PDA/ssh"
ssh-keygen -q -t rsa -b 2048 -m PEM -N "" -C rsa1 -f "$D/sd/PDA/ssh/rsa1"

# 1: keys and the host
cat > "$T/one.txt" <<S
wifi join HomeNet secret123
app terminal
wait 50
key menu
tap 40 8
tap 40 74
wait 20
tap 24 229
wait 20
type \\n
wait 100
tap 42 221
wait 20
term lacks error
tap 75 229
wait 20
tap 60 208
wait 20
tap 42 221
wait 20
tap 190 229
wait 20
key menu
tap 40 8
tap 40 58
wait 20
tap 24 229
wait 20
type Local
tap 100 42
wait 20
tap 90 66
wait 20
tap 100 64
type 127.0.0.1
tap 100 84
type \\b\\b$PORT
tap 100 104
type $USER_NAME
tap 120 122
wait 20
tap 120 146
wait 20
tap 20 229
wait 20
tap 180 229
wait 20
S
"$SIM" --headless --script "$T/one.txt" --panel jdi027 --out-dir "$T" --data-dir "$D"
test -f "$D/flash/ssh/keys/almanac" || { echo "no key made"; exit 1; }
test -f "$D/flash/ssh/keys/rsa1" || { echo "rsa1 not imported"; exit 1; }
test ! -f "$D/sd/PDA/ssh/rsa1" || { echo "rsa1 still on the card"; exit 1; }
grep -q '"key":"almanac"' "$D/flash/term.json" || { cat "$D/flash/term.json"; exit 1; }
cat "$D/sd/PDA/ssh/almanac.pub" "$D/flash/ssh/keys/rsa1.pub" >> "$T/authorized_keys"

# 2: log in with each key
cat > "$T/two.txt" <<S
wifi join HomeNet secret123
app terminal
wait 50
key menu
tap 40 8
tap 40 58
wait 20
tap 30 229
term await Trust it (yes/no)?
type yes\\n
term await Logged in.
type echo almanac-\$((6*7))\\n
term await almanac-42
wait 61000
type echo k-\$((1+1))\\n
term await k-2
wait 61000
type echo k-\$((1+2))\\n
term await k-3
type exit\\n
term await The session ended.
key menu
tap 40 8
tap 40 58
wait 20
tap 130 229
wait 20
tap 120 122
wait 20
tap 120 162
wait 20
tap 20 229
wait 20
tap 180 229
wait 20
key menu
tap 110 8
tap 150 80
wait 20
key menu
tap 40 8
tap 40 58
wait 20
tap 30 229
term await Logged in.
term lacks Trust it
type echo rsa-\$((40+2))\\n
term await rsa-42
type exit\\n
term await The session ended.
screenshot $T/end.png
S
"$SIM" --headless --script "$T/two.txt" --panel jdi027 --out-dir "$T" --data-dir "$D"

# keepalives went out while the first session sat idle (two 61 s waits), and the server
# answered them (the session lived on)
N=$(grep -c "rtype keepalive@libssh2.org want_reply 1" "$T/sshd.log" || true)
[ "$N" -ge 2 ] || { echo "keepalives seen by sshd: $N (want 2 or more)"; exit 1; }
