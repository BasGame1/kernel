# Neo

## Overview
**Neo** is an isolated box for security written in Rust. Its job is to provide some security apis while making sure of the intergrity of the kernel

> [!TIP]
> Neo can be compared to android's trusty, they maintain a similar function with the difference that trusty is just for the android OS and trusty is for the kernel of every OS

Neo is responsible for:
- Verify the kernel and itself on boot and real time
- Cryptographic signature validation for kernel updates.
- Create randomized numbers
- Validates is a file is malware (know hashes table)
- Managing SSH keys

---

## APIs

The request (mail) must have this format

- In rust
```rust
#[repr(C, align(64))]
pub struct Mail {
    pub request: u32, // action to do
    pub status: u32, // status to respond
    pub payload_len: u32, // lenght of the message
    pub signature_len: u32, // lenght of the signature
    pub payload: [u8; MAX_PAYLOAD_SIZE], // message
    pub signature: [u8; 64], // Signature
    pub hash: [u8; HASH_LEN], // 32-byte SHA-256 digest
    pub random: u64, // 64-bit random entropy generated
}
```
### method againt TOCTOU
To prevent Time-Of-Check to Time-Of-Use (TOCTOU) race conditions from supervisor code modifying the mailbox during cryptographic operations, Neo immediately snapshots request data into an isolated enclave buffer (`PRIVATE_BUFFER`) before processing.

---

## Measured Boot & Runtime Attestation Loop

### Measured Boot Verification
During bootstrap, `boot_neo()` calculates the SHA-256 hash of the entire kernel memory image (`kernel_base` to `kernel_base + kernel_len`) and validates it against `expected_kernel_hash`:
- Verification is performed using `constant_time_eq()` to prevent timing side channels.
- If the signature does not match, Neo invokes `security_panic()`:
  - Sets mailbox status to `STATUS_PANIC` (`0xDEAD_DEAD`).
  - Halts the CPU via `wfi` / `hlt` in an infinite loop.

### Runtime Integrity Patrol
Once the system is running, Neo executes a patrol loop:
- Every 25,000 spin cycles, Neo recomputes the SHA-256 digest of kernel text/read-only data and all registered userspace or partition regions (`CMD_REGISTER_PATROL`, up to 4 regions).
- If runtime tampering, memory corruption, or rootkit hooks are detected, Neo immediately calls `security_panic()` and halts the machine.

### Hardware Fingerprinting & Device-Bound Keys
- `compute_hardware_fingerprint()` hashes domain tag `LYNCEX-HWFP-V1`, `SEED`, and per-arch identity registers (RISC-V `mvendorid`/`marchid`/`mimpid`/`mhartid`, x86/x86_64 `cpuid` leaf 0 & 1, AArch64 `midr_el1`/`mpidr_el1`, ARM32 `MIDR`).
- `derive_device_key()` derives a device-bound HMAC-SHA256 key (`LYNCEX-DEVKEY-V1 || fp`) so sealed data and authenticated messages fail on different hardware.

### Software OTP Fuses & Sealed Partition
- Software OTP fuses (`CMD_FUSE_BURN` / `CMD_FUSE_READ`) only transition bits `0 -> 1` and lock permanently when bit `63` is burned.
- `CMD_SEAL_DATA` / `CMD_UNSEAL_DATA` provide Encrypt-then-MAC (SHA-256 CTR stream cipher + device-bound HMAC-SHA256) for an encrypted, integrity-checked data partition.
- Optional Cargo features `efuses` and `rpmb` indicate hardware eFuse / RPMB backend support (`hw_caps` byte in `CMD_FUSE_READ`).

> [!CAUTION]
> Without hardware `efuses`/`rpmb`, `FUSE_BITS`, `ROLLBACK_COUNTER`, and `MAIL_SEQ` live in volatile RAM and reset on power loss.

### Hardware-Isolated Neo (`config/neo.struc`) & External Trust Engine
- Pass `USE_NEO_HW_ISOLATION=1` (and optional `NEO_STRUC_FILE=config/neo.struc`) to configure Neo on a separate isolated chip (`NEO_ARCH` independent from main `ARCH`, plus `ADR`, `LITTLE_K`, `MEM_SIZE`, `OWN_SSD`, `PARTITION_OWN_SSD`, `DECRYPT_AT_CHANGE`, `NO_ENCRYPTION`, `ALLOW_UPDATES`, `BUILD_ALONE`, `USE_ROM`).
- The build warns if `NO_ENCRYPTION=1` or `ALLOW_UPDATES=0` is set in `neo.struc`.
- Pass `USE_EXTERNAL_TRUST_ENGINE=1` to delegate trust operations to an existing hardware trust engine (e.g., ARM TrustZone) via the immutable `ext_trust_register()` dispatch table.

### Partition Systems & Neo Section Layout
- **Partition security levels** (`PARTITION_LEVEL`):
  - `secure` (default): `/neo` is `RE` (write for update engine only); `/secure` is `R` (write for Neo only); `/boot` is `RE` (write for PID 0 / update engine).
  - `normal`: Neo resides inside `/boot`; `/secure` is `RW` for privileged SIDs.
  - `permissive`: `/secure` disabled; Neo resides in `/boot`; emits compile-time and boot-time warnings (testing only).
- **Neo internal sections** (never RWX):
  - **RO section**: hardcoded keys, salt, and `RO_KEYS_DIGEST` verified on every `trap_handler()` call (`security_panic()` on mismatch).
  - **RX section**: Neo executable code only.
  - **RW section**: transient working buffers (`PRIVATE_BUFFER`, HMAC blocks, key buffers), wiped via `zeroize()` after every call.
- **Optional hardware backends** (Cargo features / `Makefile` flags):
  - `efuses` (`USE_EFUSES=1`, `EXP_USE_EFUSE_HW=1`)
  - `rpmb` (`USE_RPMB=1`)
  - `tpm` (`EXP_USE_TPM=1`)
  - `neo_partition` (`USE_NEO_PARTITION=1`), `enforce_ro_neo` (`ENFORCE_RO_NEO=1`)
  - `neo_hw_isolation` (`USE_NEO_HW_ISOLATION=1`), `external_trust_engine` (`USE_EXTERNAL_TRUST_ENGINE=1`)
  - `hw_caps` byte in `CMD_FUSE_READ` reports compiled hardware features (bit 0 = `efuses`, bit 1 = `rpmb`).

---

## Mailbox Command Reference

| Opcode | Operation | Input Parameters | Output | Description |
|---|---|---|---|---|
| `1` | `GET_HASH` | `payload`, `payload_len` | `hash` | Computes SHA-256 digest of supplied buffer |
| `2` | `GET_RANDOM` | None | `random` | Returns 64 bits of hardware/timer mixed entropy |
| `3` | `VERIFY_UPDATE`| `payload`, `signature` | `status` | Authenticates update payload via HMAC-SHA256 with `update.key` |
| `4` | `IS_MALWARE` | `payload`, `payload_len` | `status` | Checks SHA-256 against malware signature database |
| `5` | `AUTH_CREATOR` | `payload` | `status` | Constant-time credential check with 5-failure lockout |
| `6` | `SET_SSH_KEY` | `payload` (SSH key) | `status` | Stores authorized SSH key (requires authentication) |
| `7` | `GET_SSH_KEY` | None | `payload` | Returns active SSH key (requires authentication) |
| `8` | `GET_HW_FINGERPRINT` | None | `hash` | Returns 32-byte SHA-256 hardware fingerprint |
| `9` | `SECURE_MSG` | `payload` (`seq \|\| body`), `signature` | `hash` | Device-bound HMAC-SHA256 + anti-replay `MAIL_SEQ` |
| `10` | `FUSE_BURN` | `payload` (8-byte LE mask) | `hash` | Auth required; burns OTP fuse bits (`0 -> 1`); bit 63 locks permanently |
| `11` | `FUSE_READ` | None | `hash` | Reads fuses (0..7), rollback counter (8..15), `hw_caps` (16) |
| `12` | `SEAL_DATA` | `payload` (plaintext) | `payload`, `hash` | Encrypt-then-MAC (`nonce \|\| ciphertext`, tag in `hash`) |
| `13` | `UNSEAL_DATA` | `payload` (`nonce \|\| ct`), `hash` | `payload` | Verifies HMAC-SHA256 in constant time before decrypting |
| `14` | `REGISTER_PATROL` | `payload` (`base`, `len` u64 LE) | `status` | Auth required; adds userspace/partition region to integrity patrol |
| `15` | `VERIFY_NAMEDKEY` | `payload` (`old_len \|\| old \|\| new`) | `status` | Checks >= 2 of 4 `'00'`-separated NamedKey fields match |
| `16` | `SOS_UPDATE` | `payload` (`opt \|\| arg`) | `status` | Auth required; failsafe: `1`=replace key, `2`=rollback, `3`=disable, `4`=killswitch |

---

## Status Codes
- `1` (`STATUS_SUCCESS`): Operation completed successfully.
- `2` (`STATUS_ERR_PAYLOAD_OVERSIZED`): Payload exceeds `MAX_PAYLOAD_SIZE` (4096 bytes).
- `3` (`STATUS_ERR_RANDOM_FAILED`): Entropy generation failed.
- `4` (`STATUS_ERR_SIG_MISMATCH`): Cryptographic signature verification failed.
- `5` (`STATUS_MALWARE_DETECTED`): Payload hash matches known malware entry.
- `6` (`STATUS_ERR_AUTH_FAILED`): Authentication failed, locked out, or command issued unauthenticated.
- `7` (`STATUS_ERR_INVALID_CMD`): Unrecognized opcode or malformed input.
- `8` (`STATUS_ERR_REPLAY`): Sequence number replayed or out of order (`seq <= MAIL_SEQ`).
- `9` (`STATUS_ERR_FUSE_LOCKED`): OTP fuses are permanently locked.
- `10` (`STATUS_ERR_PATROL_FULL`): Maximum patrol regions (4) already registered.
- `0xDEADDEAD` (`STATUS_PANIC`): Security integrity violation detected.

---

## Side-Channel Mitigation
All string and hash comparisons inside Neo use constant-time operations to avoid timing attacks

```rust
fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    let mut diff = 0u8;
    for (x, y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}
```

---

## Bugs
- Neo's security is tested in source code with every little change in the code by AI powered bots to find security vulnerabilities, nevertheless, to however is reading this, if you find a bug please report it inmediately
