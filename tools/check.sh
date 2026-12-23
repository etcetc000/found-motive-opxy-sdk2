#!/bin/sh
# Build check: apply the SDK patches to open-xy 487db4cc, then run open-xy's own
# machine checks (host tests, browser preview build, CPU estimate) on this repository.
# Usage: tools/check.sh /path/to/open-xy-checkout-at-487db4cc [--firmware]
# Needs python3, a C++ compiler for host tests, and clang++ with wasm32 and wasm-ld
# for previews (pass CXX=/path/to/clang++). --firmware needs open-xy's pinned
# Blackfin tools in local/toolchain (see open-xy docs/toolchain.md). No firmware
# files are read or written.
set -e
here="$(cd "$(dirname "$0")/.." && pwd)"
sdk="${1:?usage: check.sh /path/to/open-xy [--firmware]}"
shift || true
# Reject mixed checkouts before applying historical patches.
if grep -Eq '"sdk"[[:space:]]*:[[:space:]]*"\^?2\.' "$here"/machines/*/machine.json; then
    echo "This branch contains SDK 2 machines. Use tools/check_sdk2.py instead." >&2
    exit 1
fi
"$here/sdk-patches/apply.sh" "$sdk"
cd "$sdk"
args=""
for m in "$here"/machines/*; do args="$args --machine $m"; done
cxx=""
[ -n "$CXX" ] && cxx="--cxx $CXX"
python3 sdk.py test $args --extension "$here/extensions/looper" $cxx "$@"
