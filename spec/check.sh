#!/bin/sh
set -u
here=$(cd "$(dirname "$0")" && pwd)
TAYLOR_SPEC=$(cd "${TAYLOR_SPEC:-$here/../../taylor/spec}" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp -R "$here"/*.tla "$here"/*.cfg "$here"/witnesses "$TAYLOR_SPEC"/trits.tla "$TAYLOR_SPEC"/taylor.tla "$work"
cd "$work"

SAMPLES=10000
SEED=1
DEPTH=31
failed=0

expect() {
  want=$1
  shift
  everystate "$@" > /dev/null
  got=$?
  if [ "$got" -eq "$want" ]; then
    echo "ok   exit $got: $*"
  else
    echo "FAIL exit $got, expected $want: $*"
    failed=1
  fi
}

expect 0 truman_test.tla
for cfg in truman_test_*.cfg; do
  expect 12 -config "$cfg" truman_test.tla
done
expect 0 -simulate num=$SAMPLES -seed $SEED -depth $DEPTH random_calls.tla
for cfg in witnesses/*.cfg; do
  expect 12 -simulate num=$SAMPLES -seed $SEED -depth $DEPTH -config "$cfg" random_calls.tla
done

exit $failed
