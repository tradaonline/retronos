#!/bin/sh
set -eu
src=${1:?launcher path required}
command -v bash >/dev/null
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT
app=$fixture/oldbits-hub
mkdir -p "$app/assets" "$app/games/sunshine" "$app/data/run"
cp "$src" "$fixture/OldBits Hub.sh"
cat > "$app/lbhub" <<'EOF'
#!/bin/sh
set -eu
if test -e data/played; then
    echo reopened >> data/trace
    exit 0
fi
if test -e data/trace; then exit 0; fi
test ! -e data/launch.cmd
printf '%s\n' request > data/trace
case ${BAD:-0} in
    1) printf "GAME_ID='sunshine'\nGAME_SH='$(pwd)/data/run/sunshine.bash'\nGAME_DIR='%s/sunshine'\nGAME_VER='1'\nGAME_NOINTRO=1\ntouch data/injected\n" "$LBHUB_ROOT" > data/launch.cmd ;;
    *) printf "GAME_ID='sunshine'\nGAME_SH='$(pwd)/data/run/sunshine.bash'\nGAME_DIR='%s/sunshine'\nGAME_VER='1'\nGAME_NOINTRO=1\n" "$LBHUB_ROOT" > data/launch.cmd ;;
esac
cat > data/run/sunshine.bash <<'GAME'
[[ $LB_NO_INTRO == 1 ]] || exit 99
printf '%s\n' played >> "${0%/run/*}/trace"
touch "${0%/run/*}/played"
exit 7
GAME
EOF
sh "$fixture/OldBits Hub.sh"
test "$(cat "$app/data/trace")" = "$(printf 'request\nplayed\nreopened')" || {
    echo 'FAIL: Play did not run the generated launcher and reopen Hub'; exit 1;
}
grep -q '^game sunshine exited rc=7$' "$app/data/launch.log"
rm "$app/data/played" "$app/data/trace"
BAD=1 sh "$fixture/OldBits Hub.sh"
test "$(cat "$app/data/trace")" = request
test ! -e "$app/data/injected"
grep -q 'invalid OldBits launch request' "$app/data/launch.log"
echo 'PASS: Play, game failure, return to Hub, malformed handoff rejected'
