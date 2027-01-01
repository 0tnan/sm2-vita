#!/bin/zsh
# Build the native EE library a host emulator loads (Play! with patch 0003,
# SM2_EE_NATIVE=<gendir>/libsm2ee.dylib):
#   ./hostbuild.sh <gendir> [-O1|-O2] [-DEE_POISON]
setopt null_glob
E=$(cd "$(dirname "$0")" && pwd)
G=$(cd "$1" && pwd); shift
OPT=${1:--O1}; [ $# -gt 0 ] && shift
O=$G/host$1; mkdir -p $O; rm -f $O/*.o
F=(-fPIC $OPT $@ -ffp-contract=off -fno-strict-aliasing -Wno-unused-variable -Wno-unused-label -I $E -I $G)
ls $G/ee_code*.c $G/ee_table.c $E/ee_host.c $E/vu0.c | xargs -P 10 -I{} sh -c 'clang "$@" -c "$0" -o '$O'/$(basename "$0").o' {} $F || exit 1
clang -shared $O/*.o -o $G/libsm2ee$1.dylib && ls -la $G/libsm2ee$1.dylib
