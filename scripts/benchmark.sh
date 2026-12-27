#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "=== Lyncex Kernel Security & Benchmark Report ==="
echo "Date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
echo ""

echo "--- 1. Static Security Scan ---"
./scripts/security_scan.sh
echo ""

echo "--- 2. ASan/UBSan Security Unit Tests ---"
gcc -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
   -D__USE_KASLR__ -D__USE_FUNC_HASH__ -D__USE_AUDIT__ \
   -Iinclude tests/security_test.c utils/security.c -o /tmp/security_test
/tmp/security_test
rm -f /tmp/security_test
echo ""

echo "--- 3. Exhaustive GID-to-GID IPC & PKCALL Matrix (324 pairs) ---"
gcc -O1 -Wall -Wextra -Werror -fsanitize=address,undefined \
   -Iinclude tests/ipc_matrix_test.c -o /tmp/ipc_matrix_test
/tmp/ipc_matrix_test
rm -f /tmp/ipc_matrix_test
echo ""

echo "--- 4. Binary Sizes & Section Breakdown (if out/kernel exists) ---"
if [ -f out/kernel ]; then
   ls -lh out/kernel out/kernel.bin
   if command -v riscv64-unknown-elf-size >/dev/null 2>&1; then
      riscv64-unknown-elf-size out/kernel || true
   fi
fi
echo ""

echo "--- 5. POSIX Syscall Coverage (Antartica dispatch table) ---"
if [ -f antartica/antartica.c ]; then
   SYSCALL_COUNT=$(grep -cE '^\s*long sys_[a-zA-Z0-9_]+\(' antartica/antartica.c || echo 0)
   echo "Implemented Linux/POSIX syscall handlers in antartica/antartica.c: ${SYSCALL_COUNT}"
fi
echo ""

echo "--- 6. QEMU Boot Timing (riscv32, if out/kernel is ELF32 RISC-V) ---"
if [ -f out/kernel ] && command -v qemu-system-riscv32 >/dev/null 2>&1; then
   if file out/kernel | grep -q "32-bit.*RISC-V"; then
      START_NS=$(date +%s%N)
      timeout 2s qemu-system-riscv32 -machine virt -bios none -kernel out/kernel \
         -display none -monitor none -serial file:/tmp/bench_serial.log \
         -drive file=disk.img,if=none,format=raw,id=hd0 \
         -global virtio-mmio.force-legacy=false -device virtio-blk-device,drive=hd0 >/dev/null 2>&1 || true
      END_NS=$(date +%s%N)
      ELAPSED_MS=$(( (END_NS - START_NS) / 1000000 ))
      LINES=$(wc -l < /tmp/bench_serial.log 2>/dev/null || echo 0)
      echo "QEMU run wall-clock: ${ELAPSED_MS} ms (2s cap), serial lines emitted: ${LINES}"
      echo "Milestones reached:"
      grep -E "Kernel Starting|Memory Started|Virtual Memory Started|Trap Handlers Started|Clock Started|VirtIO driver loaded" /tmp/bench_serial.log | head -n 10 || true
      rm -f /tmp/bench_serial.log
   fi
fi
