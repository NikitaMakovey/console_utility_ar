#!/bin/sh
# End-to-end tests for myar. Usage: tests/run.sh path/to/myar
set -eu

BIN=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
ROOT=$(cd "$(dirname "$0")" && pwd)
WORK="$ROOT/tmp"
rm -rf "$WORK"
mkdir -p "$WORK/src" "$WORK/out"
cd "$WORK"

fail() { echo "FAIL: $*" >&2; exit 1; }
pass() { echo "ok - $*"; }

printf 'hello\nworld\n' > src/even.txt          # 12 bytes (even)
printf 'abc'            > src/odd.txt           # 3 bytes, no trailing newline (odd)
: > src/empty.txt                               # 0 bytes
head -c 4097 /dev/urandom > src/blob.bin        # binary, odd size
chmod 755 src/blob.bin

"$BIN" r test.a src/even.txt src/odd.txt src/empty.txt src/blob.bin

[ "$(head -c 8 test.a)" = '!<arch>' ] || fail "archive magic"
pass "r creates an archive"

[ "$("$BIN" t test.a | tr '\n' ' ')" = "even.txt odd.txt empty.txt blob.bin " ] \
    || fail "t lists members"
pass "t lists members"

cat src/even.txt src/odd.txt src/empty.txt src/blob.bin > expected.out
"$BIN" p test.a > actual.out
cmp -s expected.out actual.out || fail "p prints member contents"
pass "p prints member contents"

(cd out && "$BIN" x ../test.a)
for f in even.txt odd.txt empty.txt blob.bin; do
    cmp -s "src/$f" "out/$f" || fail "x extracts $f"
done
[ -x out/blob.bin ] || fail "x restores file mode"
pass "x extracts all members byte-for-byte"

"$BIN" d test.a odd.txt
[ "$("$BIN" t test.a | tr '\n' ' ')" = "even.txt empty.txt blob.bin " ] \
    || fail "d deletes a member"
cat src/even.txt src/empty.txt src/blob.bin > expected.out
"$BIN" p test.a > actual.out
cmp -s expected.out actual.out || fail "d keeps other members intact"
pass "d deletes a member"

if "$BIN" d test.a missing.txt 2>/dev/null; then fail "d of missing member must fail"; fi
if "$BIN" t src/even.txt 2>/dev/null; then fail "t of non-archive must fail"; fi
if "$BIN" t 2>/dev/null; then fail "missing args must fail"; fi
if "$BIN" q test.a 2>/dev/null; then fail "unknown key must fail"; fi
printf '!<arch>\n#1/20           0           0     0     100644  28        `\nabc' > bsd.a
if "$BIN" t bsd.a 2>/dev/null; then fail "BSD long names must be rejected"; fi
pass "errors are reported with non-zero exit status"

# Interoperability with the system ar, if it understands this format.
if command -v ar >/dev/null 2>&1 && ar t test.a >/dev/null 2>&1; then
    [ "$(ar t test.a | sed "s|/$||" | tr '\n' ' ')" = "even.txt empty.txt blob.bin " ] \
        || fail "system ar lists members"
    pass "system ar reads the archive"
else
    echo "skip - system ar does not read SysV/GNU archives here"
fi

echo "all tests passed"
