#!/bin/sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
build=${1:-$(mktemp -d)}
mkdir -p "$build"
cd "$build"
"${QMAKE:-qmake6}" "$here/files.pro" CONFIG+=release
make -j"${JOBS:-2}"
PYTHON=${PYTHON:-python3} ./filestest
