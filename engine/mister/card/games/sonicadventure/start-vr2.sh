#!/bin/bash
# starts the game each time MiSTer loads the core under its name, until the
# MiSTer is switched off. one of these runs at a time. what it did goes to
# /tmp/sonic-adventure-vr2.log
D=$(cd "$(dirname "$0")" && pwd)
NAME="Sonic Adventure VR2"
exec 9>> /tmp/sonic-adventure-vr2.lock
flock -n 9 || exit 0
exec > /tmp/sonic-adventure-vr2.log 2>&1
say() { echo "$(date +%T) $*"; }
loaded() {
  [ "$(cat /tmp/CORENAME 2> /dev/null)" = "$NAME" ] || return 1
  case "$(cat /tmp/RBFNAME 2> /dev/null)" in Pinedra*) ;; *) return 1 ;; esac
}
say "waiting for the core"
while :; do
  until loaded; do sleep 1; done
  # a game that the core's last load left still ends by itself
  for i in 1 2 3 4 5; do pidof play-vr2 > /dev/null || break; sleep 1; done
  began=$(date +%s)
  say "starting the game"
  "$D/run-vr2.sh" 9>&- < /dev/null
  say "the game ended with $?"
  # MiSTer writes the core's name at each load, and again some 4 seconds later.
  # one written since is the core loaded over the game, which starts again
  [ $(($(stat -c %Y /tmp/CORENAME) - began)) -gt 8 ] && continue
  if loaded; then
    timeout 5 sh -c 'echo "load_core /media/fat/menu.rbf" > /dev/MiSTer_cmd'
    while loaded; do sleep 1; done
  fi
done
