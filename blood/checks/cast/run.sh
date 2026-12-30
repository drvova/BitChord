#!/bin/sh
# Finds and plays on two speakers that aren't there: a Chromecast and a DLNA one, played by home.py. Needs Python and openssl.
set -eu
cd "$(dirname "$0")/../.."
out=target/checks/cast
mkdir -p "$out"
rm -f "$out"/report*
python=$(command -v python3 || command -v python)
# Git's shell on Windows takes "/CN=" for a folder.
MSYS_NO_PATHCONV=1 openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=Attic" -keyout "$out/key.pem" -out "$out/cert.pem" 2> /dev/null
blood build bitchord.checks.cast.main -o "$out/cast"
# A Mac asks its owner before a program may look around at home, and on a build machine nobody answers. Root isn't asked.
as=
if [ "$(uname -s)" = Darwin ] && [ -n "${CI:-}" ]; then as="sudo -n"; fi
$as "$python" checks/cast/home.py "$out/cert.pem" "$out/key.pem" "$out/report" &
home=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do [ -e "$out/report.ready" ] && break; sleep 1; done
said=0
$as "$out/cast" "${1:-audio/testdata/tone.m4a}" || said=1
: > "$out/report.stop"
wait $home || said=1
exit $said
