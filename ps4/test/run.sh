#!/usr/bin/env bash
# Runs the PS4 core against the Android app's server class on a PC. Needs gcc, java, python3.
set -u
cd "$(dirname "$0")"; B=$(mktemp -d); fail=0
gcc -O2 -g -Wall -Wextra ${SAN:-} -o "$B/sim" plat_host.c ../src/{core,link,pkg,httpd}.c -lpthread || exit 1
javac -d "$B" ../../android/app/src/main/java/app/pkgbridge/{BridgeServer,PkgHeader}.java PhoneSim.java 2>&1 | grep -v "Picked up"
python3 make_pkg.py "$B/big.pkg" 5000000123 app; python3 make_pkg.py "$B/app.pkg" 300000077 app
python3 make_pkg.py "$B/damaged.pkg" 300000077 damaged; python3 make_pkg.py "$B/patch.pkg" 60000000 patch; python3 make_pkg.py "$B/junk.pkg" 9000000 junk
port=9700
t() { # name file expected "phone args" env...
  local name=$1 f=$B/$2 want=$3 ph=$4; shift 4; port=$((port+1)); echo "== $name"
  java -cp "$B" PhoneSim $port "$f" $ph 2>/dev/null & local j=$!
  env PHONE=$port "$@" "$B/sim" "$f" "$want" || fail=1
  kill $j; wait $j 2>/dev/null
}
t "stream 5 GB, three connections"        big.pkg   DONE  "" X=
t "stream, cable pulled three times"      app.pkg   DONE  "" DROPS=3 SEED=5
t "copy first, cable pulled twice"        app.pkg   DONE  "" COPY=1 DROPS=2
t "already installed: replace"            app.pkg   DONE  "" INSTALLED=1 UNINSTALLS=1
t "already installed: say no"             app.pkg   READY "" INSTALLED=1 SAY_NO=1
t "update present: never uninstalls app"  patch.pkg ERROR "" INSTALLED=1
t "cancel from the phone (stream)"        big.pkg   READY "cancel 200000000" X=
t "cancel from the phone (copy)"          big.pkg   READY "cancel 50000000" COPY=1
t "file removed on the phone"             app.pkg   ERROR "lose 90000000" X=
t "glitches on the cable are repaired"   app.pkg   DONE  "" FLIPS=3 VERBOSE=1
t "damaged file is named as the cause"   damaged.pkg ERROR "" REJECT=1 VERBOSE=1
t "not a package"                         junk.pkg  ERROR "" X=
rm -f "${B:?}"/*.pkg
[ $fail = 0 ] && echo "ALL PASSED" || { echo "SOME FAILED"; exit 1; }
