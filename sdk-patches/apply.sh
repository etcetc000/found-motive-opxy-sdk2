#!/bin/sh
# Apply the Found Motive SDK patches to an open-xy checkout at 487db4cc.
# Usage: apply.sh /path/to/open-xy
set -e
here="$(cd "$(dirname "$0")" && pwd)"
target="${1:?usage: apply.sh /path/to/open-xy}"
cd "$target"
want=487db4cc2617d2327ac4fb0579aa973763debd68
have="$(git rev-parse HEAD)"
if [ "$have" != "$want" ]; then
  echo "warning: open-xy is at $have, the patches were made for $want" >&2
fi
for p in "$here"/0001-looper-live-input/*.patch \
         "$here"/0002-sdk-support-for-machines/*.patch \
         "$here"/0003-play-held/*.patch; do
  echo "applying $(basename "$p")"
  git apply --whitespace=nowarn "$p"
done
echo "done"
