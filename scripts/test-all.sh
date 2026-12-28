#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

if ! command -v make >/dev/null 2>&1; then
   echo "make not installed"
   exit 1
fi

run_qemu_check() {
   local make_arch="$1"
   local qemu_bin="$2"
   shift 2
   local qemu_args=("$@")

   if ! command -v "$qemu_bin" >/dev/null 2>&1; then
      echo "SKIP: $qemu_bin not installed"
      return 0
   fi

   echo "=== Build & QEMU test: $make_arch ($qemu_bin) ==="
   rm -f out/kernel.ld
   make "$make_arch" QEMU=1 >/dev/null
   local log="/tmp/test_all_${make_arch}.log"
   timeout 5s "$qemu_bin" "${qemu_args[@]}" -display none -monitor none -serial "file:$log" >/dev/null 2>&1 || true
   local lines errors
   lines=$(wc -l < "$log" 2>/dev/null || echo 0)
   errors=$(grep -c '\[ERROR\]' "$log" 2>/dev/null || true)
   echo "  lines=$lines errors=$errors"
   rm -f "$log"
}

DRIVE_ARGS=()
if [ -f "$ROOT_DIR/disk.img" ]; then
   DRIVE_ARGS=(-drive "file=$ROOT_DIR/disk.img,if=none,format=raw,id=hd0" -global virtio-mmio.force-legacy=false -device virtio-blk-device,drive=hd0)
fi

run_qemu_check riscv qemu-system-riscv32 -machine virt -bios none -kernel out/kernel "${DRIVE_ARGS[@]}"
run_qemu_check arm qemu-system-arm -M virt -cpu cortex-a15 -kernel out/kernel
run_qemu_check x86_64 qemu-system-x86_64 -kernel out/kernel32.elf

echo "All tests finished"
