#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd -P)
app=$here/oldbits-hub
umask 077
mkdir -p "$app/data/run" "$app/games"
exec >>"$app/data/launch.log" 2>&1
command -v bash >/dev/null || { echo 'OldBits needs Bash from Retronos firmware'; exit 1; }
rt=$(mktemp -d /tmp/oldbits-hub.XXXXXX)
trap 'rm -rf "$rt"' EXIT
trap 'exit 143' TERM
trap 'exit 130' INT
cp "$app/lbhub" "$rt/lbhub"
chmod 700 "$rt/lbhub"
ln -s "$app/assets" "$rt/assets"
ln -s "$app/data" "$rt/data"
[ ! -d "$app/intro" ] || ln -s "$app/intro" "$rt/intro"
cd "$rt"
export LBHUB_ROOT="$app/games" LBHUB_MENU="$here" LBHUB_NO_CARD_SCAN=1
export LBHUB_SDL=/usr/lib/libSDL2-2.0.so.0

play() {
    # launch.cmd is data, never source it as root. Use only the Hub-generated
    # launcher under data/run and let it handle the game's noexec fallback.
    id=$(sed -n "s/^GAME_ID='\([a-zA-Z0-9_-][a-zA-Z0-9_-]*\)'$/\1/p" data/launch.cmd)
    case $id in ''|*[!a-zA-Z0-9_-]*) return 1 ;; esac
    script=$rt/data/run/$id.bash
    game=$LBHUB_ROOT/$id
    intro=$(sed -n 's/^GAME_NOINTRO=\([01]\)$/\1/p' data/launch.cmd)
    case $intro in 0|1) ;; *) return 1 ;; esac
    awk -v id="$id" -v script="$script" -v game="$game" -v intro="$intro" '
        BEGIN { q=sprintf("%c",39) }
        NR==1 && $0=="GAME_ID=" q id q { next }
        NR==2 && $0=="GAME_SH=" q script q { next }
        NR==3 && $0=="GAME_DIR=" q game q { next }
        NR==4 && /^GAME_VER=\047[A-Za-z0-9._-]+\047$/ { next }
        NR==5 && $0=="GAME_NOINTRO=" intro { next }
        { bad=1 }
        END { exit (bad || NR!=5) }
    ' data/launch.cmd || return 1
    if [ ! -f "$script" ] || [ -L "$script" ] || [ ! -d "$game" ] ||
        [ "$(realpath "$script")" != "$app/data/run/$id.bash" ] ||
        [ "$(realpath "$game")" != "$game" ]; then
        echo "OldBits game $id: generated launcher or game directory missing"
        return 0
    fi
    rc=0
    LB_NO_INTRO=$intro bash "$script" || rc=$?
    printf 'game %s exited rc=%s\n' "$id" "$rc"
}

while :; do
    rm -f data/launch.cmd
    ./lbhub
    [ -f data/launch.cmd ] || break
    play || echo 'invalid OldBits launch request'
done
