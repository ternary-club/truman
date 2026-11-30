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

assemble() {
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
    if assemble "$work/stage1.ter" "$dir/a.try" "$dir/b.ter" "$dir/run.json"; then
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

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

echo "stage 0: truman compiles bootstrap/terry.tru"
"$TRUMAN" "$here/terry.tru" --emit-terry "$work/stage1.try" -o "$work/stage1.ter"
echo "  stage1.try: $(wc -l < "$work/stage1.try" | tr -d ' ') lines; stage1.ter: $(wc -c < "$work/stage1.ter" | tr -d ' ') bytes"

echo "stage 1: stage1.ter, run on TAYLOR, assembles stage1.try"
start=$(now)
if ! assemble "$work/stage1.ter" "$work/stage1.try" "$work/stage1b.ter" "$work/self.json"; then
    cat "$work/self.json.out"
    echo "FAIL: stage 1 did not assemble its own TERRY"
    exit 1
fi
echo "  $(steps "$work/self.json") instructions, $(seconds "$start" "$(now)") s"
cmp "$work/stage1.ter" "$work/stage1b.ter"
echo "  fixed point holds: stage1b.ter is byte-identical to stage1.ter"

python3 -c "print('Start'); print('    3a = ' + ' + '.join(['3b'] * 200))" > "$work/deep.try"
echo "stage 1 against stage 0 on tests/programs (TERRY from truman), bootstrap/stress.try and a too-deep expression"
export TRUMAN TERRYC TAYLOR BUDGET
{ ls "$root"/tests/programs/*.tru; echo "$here/stress.try"; echo "$work/deep.try"; } |
    xargs -P "$JOBS" -I{} sh "$0" --case "$work" {} > "$work/cases.txt"
sort "$work/cases.txt" | sed 's/^/  /'

status=0
expect() {
    line=$(grep "^$1:" "$work/cases.txt" || echo "$1: missing")
    case "$line" in
        *"OUTPUT WRITTEN"*) echo "FAIL: $line"; status=1 ;;
        *"$2"*) ;;
        *) echo "FAIL: $line"; status=1 ;;
    esac
}
for t in "$root"/tests/programs/*.tru; do
    case "$(basename "$t")" in
        triples.tru) expect triples.tru "rejected: outside the TERRY subset" ;;
        *) expect "$(basename "$t")" ": identical;" ;;
    esac
done
expect stress.try ": identical;"
expect deep.try "rejected: an expression is nested deeper"
if [ $status -eq 0 ]; then echo "all bootstrap checks passed"; fi
exit $status
