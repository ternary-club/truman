#!/bin/sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
TRUMAN=${TRUMAN:-$root/build/truman}
TERRYC=${TERRYC:-$root/build/_deps/terryc-build/terryc}
TAYLOR=${TAYLOR:-$root/../taylor/build/taylor}
BUDGET=${BUDGET:-4000000000}
JOBS=${JOBS:-4}

now() { python3 -c 'import time; print(time.time())'; }
seconds() { python3 -c "print(f'{$2 - $1:.1f}')"; }
steps() { sed 's/.*"step":\([0-9]*\).*/\1/;q' "$1"; }

run_tool() {
    rm -f "$3"
    printf '%s\n%s\n' "$2" "$3" |
        "$TAYLOR" run "$1" --allow-files --budget "$BUDGET" --dump "$4" > "$4.out" 2>&1
}

if [ "${1:-}" = "--case" ]; then
    work=$2
    source=$3
    name=$(basename "$source")
    dir="$work/cases/$name"
    mkdir -p "$dir"
    case "$source" in
        *.tru) "$TRUMAN" "$source" --emit-terry "$dir/a.try" -o "$dir/a.ter" > /dev/null ;;
        *) cp "$source" "$dir/a.try"
           "$TERRYC" "$dir/a.try" -o "$dir/a.ter" > /dev/null 2>&1 || rm -f "$dir/a.ter" ;;
    esac
    start=$(now)
    if run_tool "$work/stage1.ter" "$dir/a.try" "$dir/b.ter" "$dir/run.json"; then
        if [ ! -e "$dir/a.ter" ]; then result="ACCEPTED, stage 0 rejects it"
        elif cmp -s "$dir/a.ter" "$dir/b.ter"; then result=identical
        else result=DIFFERENT; fi
    else
        result="rejected: $(head -n 1 "$dir/run.json.out" | sed 's/.*error: //')"
        if [ -e "$dir/b.ter" ]; then result="$result, OUTPUT WRITTEN"; fi
    fi
    echo "$name: $result; $(steps "$dir/run.json") instructions, $(seconds "$start" "$(now)") s"
    exit 0
fi

if [ "${1:-}" = "--case2" ] || [ "${1:-}" = "--case2-half" ]; then
    work=$2
    source=$3
    name=$(basename "$source")
    stage2="$work/stage2.ter"
    dir="$work/cases2/$name"
    if [ "$1" = "--case2-half" ]; then
        stage2="$work/stage2half.ter"
        dir="$work/cases2half/$name"
    fi
    mkdir -p "$dir"
    "$TRUMAN" "$source" --emit-terry "$dir/a.try" -o "$dir/a.ter" > /dev/null 2> "$dir/c.out" || true
    start=$(now)
    code=0
    run_tool "$stage2" "$source" "$dir/b.try" "$dir/run.json" || code=$?
    if [ $code -eq 0 ]; then
        if [ ! -e "$dir/a.try" ]; then result="ACCEPTED, stage 0 rejects it"
        elif cmp -s "$dir/a.try" "$dir/b.try"; then result=identical
        else result=DIFFERENT; fi
    else
        got=$(head -n 1 "$dir/run.json.out")
        want=$(head -n 1 "$dir/c.out")
        if [ $code -ne 1 ]; then result="FAILED with exit status $code: $got"
        elif [ -e "$dir/a.try" ]; then result="rejected: $(echo "$got" | sed 's/.*error: //')"
        elif [ "$got" = "$want" ]; then result="rejected as stage 0 does"
        else result="rejected DIFFERENTLY: $got; stage 0: $want"; fi
        if [ -e "$dir/b.try" ]; then result="$result, OUTPUT WRITTEN"; fi
    fi
    echo "$name: $result; $(steps "$dir/run.json") instructions, $(seconds "$start" "$(now)") s"
    exit 0
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
status=0

echo "stage 0: truman compiles bootstrap/terry.tru and bootstrap/truman.tru"
"$TRUMAN" "$here/terry.tru" --emit-terry "$work/stage1.try" -o "$work/stage1.ter"
"$TRUMAN" "$here/truman.tru" --emit-terry "$work/stage2.try" -o "$work/stage2.ter"
echo "  stage1.try: $(wc -l < "$work/stage1.try" | tr -d ' ') lines; stage1.ter: $(wc -c < "$work/stage1.ter" | tr -d ' ') bytes"
echo "  stage2.try: $(wc -l < "$work/stage2.try" | tr -d ' ') lines; stage2.ter: $(wc -c < "$work/stage2.ter" | tr -d ' ') bytes"
sed 's/^const truman_limit = @truman_frames + 6561$/const truman_limit = @truman_frames + 3280/' \
    "$work/stage2.try" > "$work/stage2half.try"
grep -q '^const truman_limit = @truman_frames + 3280$' "$work/stage2half.try"
"$TERRYC" "$work/stage2half.try" -o "$work/stage2half.ter" > /dev/null
python3 "$here/limits.py" "$work/limits"

echo "stage 1 assembles stage1.try and stage 2 compiles bootstrap/truman.tru, both on TAYLOR"
start=$(now)
run_tool "$work/stage1.ter" "$work/stage1.try" "$work/stage1b.ter" "$work/self1.json" &
self1=$!
run_tool "$work/stage2.ter" "$here/truman.tru" "$work/stage2b.try" "$work/self2.json" &
self2=$!
if ! wait $self1; then
    cat "$work/self1.json.out"
    echo "FAIL: stage 1 did not assemble its own TERRY"
    exit 1
fi
if ! wait $self2; then
    cat "$work/self2.json.out"
    echo "FAIL: stage 2 did not compile its own source"
    exit 1
fi
echo "  stage 1: $(steps "$work/self1.json") instructions; stage 2: $(steps "$work/self2.json") instructions; $(seconds "$start" "$(now)") s"
cmp "$work/stage1.ter" "$work/stage1b.ter"
echo "  stage 1 fixed point holds: stage1b.ter is byte-identical to stage1.ter"
cmp "$work/stage2.try" "$work/stage2b.try"
echo "  stage 2 fixed point holds: stage2b.try is byte-identical to stage2.try"

echo "stage 1 assembles stage 2's own TERRY on TAYLOR"
start=$(now)
if ! run_tool "$work/stage1.ter" "$work/stage2b.try" "$work/stage2b.ter" "$work/chain.json"; then
    cat "$work/chain.json.out"
    echo "FAIL: stage 1 did not assemble stage2b.try"
    exit 1
fi
echo "  $(steps "$work/chain.json") instructions, $(seconds "$start" "$(now)") s"
cmp "$work/stage2.ter" "$work/stage2b.ter"
echo "  self-hosted chain holds: stage2b.ter is byte-identical to stage2.ter"

python3 -c "print('Start'); print('    3a = ' + ' + '.join(['3b'] * 200))" > "$work/deep.try"
python3 -c "print('func main()'); print('    var a: word = 1'); print('    print(' + ' + '.join(['a'] * 200) + ')'); print('end')" > "$work/deep.tru"
export TRUMAN TERRYC TAYLOR BUDGET

echo "stage 1 against stage 0 on tests/programs (TERRY from truman), bootstrap/stress.try and a too-deep expression"
{ ls "$root"/tests/programs/*.tru; echo "$here/stress.try"; echo "$work/deep.try"; } |
    xargs -P "$JOBS" -I{} sh "$0" --case "$work" {} > "$work/cases.txt"
sort "$work/cases.txt" | sed 's/^/  /'

echo "stage 2 against stage 0 on tests/programs, tests/diagnostics, bootstrap/terry.tru and programs nested past its limits"
{ echo "$here/terry.tru"; ls "$root"/tests/programs/*.tru "$root"/tests/diagnostics/*.tru "$work"/limits/over_*.tru
  echo "$work/deep.tru"; } |
    xargs -P "$JOBS" -I{} sh "$0" --case2 "$work" {} > "$work/cases2.txt"
sort "$work/cases2.txt" | sed 's/^/  /'

echo "stage 2 with half its frame stack against stage 0 on programs at every nesting limit (bootstrap/limits.py)"
ls "$work"/limits/limit_*.tru | xargs -P "$JOBS" -I{} sh "$0" --case2-half "$work" {} > "$work/cases2half.txt"
sort "$work/cases2half.txt" | sed 's/^/  /'

expect() {
    line=$(grep "^$2:" "$1" || echo "$2: missing")
    case "$line" in
        *"OUTPUT WRITTEN"*) echo "FAIL: $line"; status=1 ;;
        *"$3"*) ;;
        *) echo "FAIL: $line"; status=1 ;;
    esac
}
for t in "$root"/tests/programs/*.tru; do
    case "$(basename "$t")" in
        triples.tru) expect "$work/cases.txt" triples.tru "rejected: outside the TERRY subset" ;;
        *) expect "$work/cases.txt" "$(basename "$t")" ": identical;" ;;
    esac
    expect "$work/cases2.txt" "$(basename "$t")" ": identical;"
done
for t in "$root"/tests/diagnostics/*.tru; do
    expect "$work/cases2.txt" "$(basename "$t")" ": rejected as stage 0 does;"
done
expect "$work/cases.txt" stress.try ": identical;"
expect "$work/cases.txt" deep.try "rejected: an expression is nested deeper"
expect "$work/cases2.txt" terry.tru ": identical;"
for t in "$work"/limits/limit_*.tru; do
    expect "$work/cases2half.txt" "$(basename "$t")" ": identical;"
done
for t in "$work"/limits/over_*.tru; do
    expect "$work/cases2.txt" "$(basename "$t")" "rejected: the program is nested deeper"
done
expect "$work/cases2.txt" deep.tru "rejected: the program is nested deeper"
if [ $status -eq 0 ]; then echo "all bootstrap checks passed"; fi
exit $status
