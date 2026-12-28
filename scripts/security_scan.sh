#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

FAIL=0

echo "[1/3] Checking for banned unsafe C functions..."
if grep -rnE '\b(strcpy|strcat|sprintf|vsprintf|gets|scanf|sscanf)\s*\(' \
   --include='*.c' --include='*.h' \
   --exclude-dir=out --exclude-dir=.git --exclude-dir=target --exclude-dir=busybox . ; then
   echo "ERROR: banned unsafe C function found"
   FAIL=1
else
   echo "OK: none found"
fi

echo "[2/3] Checking neo/src for static mut globals..."
if grep -rnE '^\s*static\s+mut\b' neo/src/ ; then
   echo "ERROR: static mut found in neo/src/"
   FAIL=1
else
   echo "OK: none found"
fi

echo "[3/3] Checking for weak key XOR magic pattern in scripts..."
if grep -rnE 'signing_key\s*\^\s*PATCH_MAGIC' scripts/ ; then
   echo "ERROR: weak XOR patch signature found"
   FAIL=1
else
   echo "OK: none found"
fi

if [ "$FAIL" -ne 0 ]; then
   echo "SECURITY SCAN FAILED"
   exit 1
fi

echo "SECURITY SCAN PASSED"
