#!/bin/sh
set -eu
repo_root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
if [ "$(uname -s)" = Linux ]; then
  python3 -B "$repo_root/tests/test_linux_gui.py"
fi
exec make -C "$repo_root/extension" test
