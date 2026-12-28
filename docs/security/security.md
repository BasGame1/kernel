# Security Architecture & Privilege Isolation

## Overview
- Security is one of the main points of this proyect, so all the code is analyze multiple times in search for vulnerabilities, commit messages with the prefix `security:` are the ones fixing this errors
- The kernel uses multiple security layers like [neo](../neo/neo.md) or [gid](#group-id)

## Access Control (GID & SID)

### Group ID
Capabilities are modeled through immutable Group Identifiers assigned at process creation:
- Each process is bound to a specific GID (e.g., `SCREEN_GID`, `KEYBOARD_GID`, `FS_GID`).
- The kernel IPC mechanism verifies permissions via `check_gid_permission(sender_pid, receiver_pid)`.
- Prevents untrusted user tasks from issuing control commands to disk, network, or hardware display drivers.
- No process can communicate with another of another GID, however, there are a few controlled exceptions, like [antartica](../linux/antartica.md) or `print()`, which all services can access for logging purposes

### Pkcalls
- The kernel uses [kcalls](../userspace/calls.md) (kernel calls), similar to linux's syscalls, its the way to communicate between kernel and userspace, the difference with the syscalls is that here there are only a few for general purposes, while syscalls are one per action
- Normal pkcalls can not access hardware devices, for that it exists Pkcalls (private kernel calls), reserved for priviledged system processes, needs a valid system id for executing

### System ID
- System ID is the key for accessing pkcalls, is only given to specific system services and is generated based on the own service, so if the process has a intruder reading or writing the SID validation will be unsuccesfull, so the pkcall will be ignored and the process dropped

This avoid code-injection and Return-Oriented Programming (ROP)

---

## Memory Protection & Hardening

### Strict W^X (Write XOR Execute)
The kernel forbids memory pages from being writable and executable simultaneously:
- Attempting to map a page with both `PTE_W` and `PTE_X` returns `-ERR_SECURITY_VIOLATION`.
- Code segments are mapped `PTE_R | PTE_X`.
- Stacks, heaps, and data segments are mapped `PTE_R | PTE_W`.
- Hardware data execution prevention (DEP/NX) is active across all page tables.

### Supervisor-Userspace Isolation
- Kernel pages are never mapped with `PTE_U`.
- User mode execution of supervisor addresses or access to supervisor memory triggers an immediate hardware page fault.
- All userspace buffers passed to system calls (`kcalls`) are checked for:
  - Canonical user address space boundaries (`[USER_MEM_START, USER_MEM_END]`).
  - Integer overflow on length arguments.
  - Alignment constraints.

### Physical Allocator Hardening
- Every page allocated via `allocate_page()` is wiped with zeros to eliminate information leaks across process lifecycles.

---

## Hardware Isolation 

> [!CAUTION]
> Only on RISCV for now

During initial bootstrap (`assembly/boot.S`), Machine mode configures Physical Memory Protection (PMP):
- Machine Mode registers (`pmpcfg0`, `pmpaddr0`) lock physical access to the firmware enclave.

---

## Kernel Hardening & Randomization

### KASLR (Address Randomization)
- `kaslr_init()` generates a page-aligned random slide at boot using hardware cycle entropy mixed with SplitMix64.
- `kaslr_randomize_addr()` applies the slide safely with overflow protection.
- Toggleable with `USE_KASLR=1` / `USE_KASLR=0` (`__USE_KASLR__`).

### Non-Public Function Hashing
- Internal (private) kernel functions are hashed with a fresh per-boot/per-request rolling salt via `func_hash_init()` and `func_hash_rotate()`.
- Public APIs remain callable by normal programs.
- Services request authorized hashes via `func_hash_get_hashes()` (returns `{random_id, hash}` dictionary) or `func_hash_resolve(caller_gid, name)`.
- Unauthorized or unknown lookups return `NOTFOUND_MAGIC` (`0x404404404`).
- `func_hash_consume()` verifies the hash and caller GID, then wipes and rotates the entry immediately so stale or replayed hashes never work again.
- Toggleable with `USE_FUNC_HASH=1` / `USE_FUNC_HASH=0` (`__USE_FUNC_HASH__`).

### Strict Kcall, Pkcall & IPC Matrix
- `check_kcall_permission()` restricts `PKCALL_MAP_DEVICE` to hardware driver GIDs (`SCREEN_GID`, `KEYBOARD_GID`, `VIRTIO_GID`, `NETWORK_GID`, `GPU_GID`, `HW_GID`) on both RISC-V and x86/x86_64.
- `check_gid_permission()` enforces a directed service-to-service IPC allowlist (no wildcard `SYSTEM_GID` bypass).
- Toggleable with `USE_STRICT_IPC=1` / `USE_STRICT_IPC=0` (`__NO_STRICT_IPC__`).

### Protected `/boot` Partition
- Writes, updates, and removals under `/boot/*` in `ext2` are denied unless the caller is kernel boot init (`current_pid == -1`) or the update engine (`UPDATE_PROCESS_GID`).
- Toggleable with `USE_BOOT_PROTECT=1` / `USE_BOOT_PROTECT=0` (`__NO_BOOT_PROTECT__`).

---

## Linux / FreeBSD-Style Protections

### Stack Smashing Protector (SSP)
- `stack_canary_init()` seeds `__stack_chk_guard` with randomized boot entropy (lowest byte zeroed to mitigate string leaks).
- `__stack_chk_fail()` records `AUDIT_CANARY_FAIL` and halts the CPU.
- Toggleable with `USE_SSP=1` / `USE_SSP=0` (`-fstack-protector-strong -D__USE_SSP__`).

### Monotonic `securelevel`
- Modeled after FreeBSD `securelevel` (`0` = boot/insecure, `1` = locked kernel/modules, `2` = highly secure, `3` = immutable policy).
- `securelevel_raise()` is strictly monotonic and cannot lower the level.

### Monotonic Privilege Drop (`pledge` / `seccomp`)
- Processes may drop capability categories (`PLEDGE_STDIO`, `PLEDGE_IPC`, `PLEDGE_FS`, `PLEDGE_NET`, `PLEDGE_HW`, `PLEDGE_UPDATE`) via `pledge_restrict()` (bitwise AND only; rights can never be regained).

### Kernel Audit Ring Buffer
- Fixed 32-entry circular buffer (`sec_audit_record()` / `sec_audit_read()`) logs denied kcalls, failed pkcalls, blocked IPC, `/boot` denials, function hash denials, `securelevel` transitions, and canary failures.
- Toggleable with `USE_AUDIT=1` / `USE_AUDIT=0` (`__USE_AUDIT__`).

---

## Compile-Time Security Flags

| Flag | Default | Macro | Description |
|---|---|---|---|
| `USE_EFUSES` | `0` | `__HAS_EFUSES__` | Enable hardware eFuse backend in kernel & Neo |
| `USE_RPMB` | `0` | `__HAS_RPMB__` | Enable hardware RPMB monotonic storage backend |
| `USE_KASLR` | `1` | `__USE_KASLR__` | Enable page-aligned KASLR slide |
| `USE_FUNC_HASH` | `1` | `__USE_FUNC_HASH__` | Enable rolling-salt private function hashing |
| `USE_STRICT_IPC` | `1` | `__NO_STRICT_IPC__` (when `0`) | Enforce strict per-GID kcall/pkcall/IPC matrix |
| `USE_BOOT_PROTECT` | `1` | `__NO_BOOT_PROTECT__` (when `0`) | Write-protect `/boot/*` outside update engine |
| `USE_SSP` | `0` | `__USE_SSP__` | Enable `-fstack-protector-strong` & stack canary |
| `USE_AUDIT` | `1` | `__USE_AUDIT__` | Enable 32-entry security audit ring buffer |
| `USE_NAMED_KEYS` | `1` | `__USE_NAMED_KEYS__` | Enable 4-field `NamedKey` verification (`'00'` separator) |
| `USE_SOS_MESSAGES` | `1` | `__USE_SOS_MESSAGES__` | Enable third-key SOS recovery packages |
| `USE_NEO_PARTITION` | `1` | `__USE_NEO_PARTITION__` | Isolate Neo storage in `/neo` partition |
| `ENFORCE_RO_NEO` | `1` | `__ENFORCE_RO_NEO__` | Verify Neo RO keys digest on every call |
| `USE_KILLSWITCH` | `1` | `__USE_KILLSWITCH__` | Enable Neo key-destroy killswitch |
| `ENFORCE_TRUSTED_ONLY` | `1` | `__ENFORCE_TRUSTED_ONLY__` | Require signed actions for trusted PID 0 |
| `PARTITION_LEVEL` | `secure` | `__PARTITION_SECURE__` / `NORMAL` / `PERMISSIVE` | Partition access level (`permissive` warns at compile & boot) |
| `MAX_BOOTLOOPS` | `5` | `__MAX_BOOTLOOPS__` | Bootloop retry threshold |
| `DISABLE_LOG_READER` | `0` | `__DISABLE_LOG_READER__` | Disable `secure_log_reader()` |
| `DISABLE_NEO_LOGS` | `0` | `__DISABLE_NEO_LOGS__` | Disable Neo log recording |
| `DISABLE_DEFAULT_FS_PATHS` | `0` | `__DISABLE_DEFAULT_FS_PATHS__` | Skip default directory creation |
| `USE_CUSTOM_FS_PATHS` | `0` | `__USE_CUSTOM_FS_PATHS__` | Read custom paths from `/boot/root.dirs` |
| `QEMU` | `1` | `__QEMU__` | Set `QEMU=0` for real hardware builds |
| `USE_CHERI` | `0` | `__USE_CHERI__` | Enable experimental CHERI capability hooks on RISC-V |
| `USE_NEO_HW_ISOLATION` | `0` | `__USE_NEO_HW_ISOLATION__` | Load Neo on isolated hardware via `NEO_STRUC_FILE` (`config/neo.struc`) |
| `USE_EXTERNAL_TRUST_ENGINE` | `0` | `__USE_EXTERNAL_TRUST_ENGINE__` | Delegate root-of-trust to external engine (e.g. ARM TrustZone) |

---

## Partition Security Levels & Logging
- **`secure`** (default): `/boot` RE (W for PID 0 / update engine), `/secure` R (W for Neo), `/data` RWE, `/ram` RWE, `/neo` RE (W for update engine).
- **`normal`**: `/boot` RWE (privileged SIDs), `/secure` RW (privileged), `/data` RWE, `/ram` RWE.
- **`permissive`**: `/boot` RWE (privileged), `/data` RWE, `/ram` RWE — emits compile-time and boot-time warnings; testing only.
- **Structured Logging**: `warning()`, `log_other()`, and `secure_log_reader()` (filters by caller PID except PID 0 / UID 1000). Shell commands: `kernellog`, `userlog`, `showlogs`.
- **SOS Recovery & `NamedKey`**: `scripts/c/create_special_update.c` builds recovery packages (`replace`, `rollback`, `disable`, `killswitch`) validated by Neo (`CMD_VERIFY_NAMEDKEY = 15`, `CMD_SOS_UPDATE = 16`).
- **Decentralized FS & `root.dirs`**: `/private`, `/kernel`, `/hw`, `/mod`, `/sw`, `/etc`, `/ram`, `/antartica`, `/su`, `/bin`, `/proc`, `/sbin`, `/config`, `/res`, `/boot`, `/boot/logs`, `/data`, `/secure`, `/neo`. `parse_root_dirs()` supports `#`, `//`, and `/* */` comments.
