#!/bin/bash
set -e

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUSYBOX_DIR="$ROOT_DIR/shell/busybox"
OUT_DIR="$ROOT_DIR/busybox/out"

compile() {
   if [ -d $OUT_DIR ]; then
      rm -rf "$OUT_DIR"
   fi
   mkdir -p "$OUT_DIR"
   make -C "$BUSYBOX_DIR" O="$OUT_DIR" ARCH="$ARCH_NAME" CROSS_COMPILE="$CROSS_COMPILE" defconfig
   sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' "$OUT_DIR/.config"
   make -C "$BUSYBOX_DIR" O="$OUT_DIR" ARCH="$ARCH_NAME" CROSS_COMPILE="$CROSS_COMPILE" oldconfig </dev/null
   make -C "$BUSYBOX_DIR" O="$OUT_DIR" ARCH="$ARCH_NAME" CROSS_COMPILE="$CROSS_COMPILE" -j"$(nproc)"
}

if [ ! -d "$BUSYBOX_DIR" ]; then
   echo "Busybox dir empty, clone as a submodule"
   exit 1
fi

case "$1" in
   arm64)
      CROSS_COMPILE=aarch64-linux-gnu-
      ARCH_NAME=arm64
      compile
      ;;
   x86_64)
      CROSS_COMPILE=x86_64-linux-gnu-
      ARCH_NAME=x86_64
      compile
      ;;
   riscv64)
      CROSS_COMPILE=riscv64-linux-gnu-
      ARCH_NAME=riscv
      compile
      ;;
   *)
      echo "Unknown arch: '$1'. Usage: $0 arm64|x86_64|riscv64"
      exit 1
      ;;
esac
