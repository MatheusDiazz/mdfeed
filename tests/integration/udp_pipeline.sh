#!/bin/sh
set -eu

generator=$1
replay=$2
handler=$3
cmake=$4
assertions=$5

directory=$(mktemp -d)
pid=
cleanup() {
  if [ -n "$pid" ]; then
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  fi
  rm -rf "$directory"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

"$generator" --output "$directory/feed.bin" --messages 50000 --symbols 8 --seed 123
"$handler" --file "$directory/feed.bin" --snapshot "$directory/file.snapshot" >"$directory/file.json"

run_udp() {
  "$handler" --udp 127.0.0.1:0 --snapshot "$directory/udp.snapshot" \
    >"$directory/udp.json" 2>"$directory/ready" &
  pid=$!
  port=
  for attempt in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    port=$(sed -n 's/^listening \([0-9][0-9]*\)$/\1/p' "$directory/ready")
    if [ -n "$port" ]; then
      break
    fi
    if ! kill -0 "$pid" 2>/dev/null; then
      break
    fi
    sleep 0.1
  done
  if [ -z "$port" ]; then
    cat "$directory/ready" >&2
    return 1
  fi

  "$replay" --file "$directory/feed.bin" --port "$port" --rate 100000 \
    --seed 262 --drop-log "$directory/dropped" "$@"
  if ! wait "$pid"; then
    cat "$directory/ready" "$directory/udp.json" >&2
    pid=
    return 1
  fi
  pid=
}

run_udp --drop-rate 0.01 --reorder 0.005
"$cmake" -DMODE=loss "-DTEST_DIR=$directory" -P "$assertions"
run_udp
"$cmake" -DMODE=clean "-DTEST_DIR=$directory" -P "$assertions"
cmp "$directory/file.snapshot" "$directory/udp.snapshot"
