#![no_std]

use core::arch::asm;
use core::cell::UnsafeCell;
use core::panic::PanicInfo;
use core::sync::atomic::{compiler_fence, AtomicBool, AtomicUsize, Ordering};

pub const MALWARE_RAW: &str = include_str!("malware-list");
pub const BUILD_SIGNATURE: &[u8] = include_bytes!("build.sig");
pub const KERNEL_SIGNATURE: &[u8] = include_bytes!("kernel.sig");
pub const KERNEL_UPDATE_KEY: &[u8] = include_bytes!("update.key");
pub const SEED: &[u8] = include_bytes!("seed.bin");
pub const CREATOR_KEY: &[u8] = include_bytes!("creator.key");

pub const MAX_PAYLOAD_SIZE: usize = 4096;
pub const HASH_LEN: usize = 32;
pub const SSH_KEY_LEN: usize = 64;
pub const MAX_MALWARE_ENTRIES: usize = 1024;

pub const STATUS_SUCCESS: u32 = 1;
pub const STATUS_ERR_PAYLOAD_OVERSIZED: u32 = 2;
pub const STATUS_ERR_RANDOM_FAILED: u32 = 3;
pub const STATUS_ERR_SIG_MISMATCH: u32 = 4;
pub const STATUS_MALWARE_DETECTED: u32 = 5;
pub const STATUS_ERR_AUTH_FAILED: u32 = 6;
pub const STATUS_ERR_INVALID_CMD: u32 = 7;
pub const STATUS_ERR_REPLAY: u32 = 8;
pub const STATUS_ERR_FUSE_LOCKED: u32 = 9;
pub const STATUS_ERR_PATROL_FULL: u32 = 10;
pub const STATUS_ERR_UPDATES_DISABLED: u32 = 11;
pub const STATUS_PANIC: u32 = 0xDEAD_DEAD;

pub const CMD_GET_HW_FINGERPRINT: u32 = 8;
pub const CMD_SECURE_MSG: u32 = 9;
pub const CMD_FUSE_BURN: u32 = 10;
pub const CMD_FUSE_READ: u32 = 11;
pub const CMD_SEAL_DATA: u32 = 12;
pub const CMD_UNSEAL_DATA: u32 = 13;
pub const CMD_REGISTER_PATROL: u32 = 14;
pub const CMD_VERIFY_NAMEDKEY: u32 = 15;
pub const CMD_SOS_UPDATE: u32 = 16;

pub const SOS_OPT_REPLACE_KEY: u8 = 1;
pub const SOS_OPT_ROLLBACK: u8 = 2;
pub const SOS_OPT_DISABLE_UPDATES: u8 = 3;
pub const SOS_OPT_KILLSWITCH: u8 = 4;

const FUSE_DISABLE_UPDATES_BIT: u64 = 1u64 << 62;
const FUSE_LOCK_BIT: u64 = 1u64 << 63;
const MAX_PATROL_REGIONS: usize = 4;
const SEAL_DOMAIN: &[u8] = b"LYNCEX-SEAL-V1";

const HWFP_DOMAIN: &[u8] = b"LYNCEX-HWFP-V1";
const DEVKEY_DOMAIN: &[u8] = b"LYNCEX-DEVKEY-V1";

#[repr(C, align(64))]
pub struct Mail {
    pub request: u32,
    pub status: u32,
    pub payload_len: u32,
    pub signature_len: u32,
    pub payload: [u8; MAX_PAYLOAD_SIZE],
    pub signature: [u8; 64],
    pub hash: [u8; HASH_LEN],
    pub random: u64,
}// mail

struct SyncCell<T>(UnsafeCell<T>);
unsafe impl<T> Sync for SyncCell<T> {}
impl<T> SyncCell<T> {
    const fn new(val: T) -> Self {
        Self(UnsafeCell::new(val))
    }
    #[inline(always)]
    fn get(&self) -> *mut T {
        self.0.get()
    }
}

const MAX_AUTH_FAILURES: usize = 5;
static AUTH_FAILURES: SyncCell<usize> = SyncCell::new(0);
static IS_AUTHENTICATED: AtomicBool = AtomicBool::new(false);
static ACTIVE_SSH_KEY_LEN: AtomicUsize = AtomicUsize::new(0);
static ACTIVE_SSH_KEY: SyncCell<[u8; SSH_KEY_LEN]> = SyncCell::new([0u8; SSH_KEY_LEN]);
static SSH_KEY_ACTIVE: AtomicBool = AtomicBool::new(false);
static MALWARE_DB: SyncCell<[[u8; HASH_LEN]; MAX_MALWARE_ENTRIES]> =
    SyncCell::new([[0u8; HASH_LEN]; MAX_MALWARE_ENTRIES]);
static MALWARE_COUNT: AtomicUsize = AtomicUsize::new(0);
static DRBG_STATE: SyncCell<[u8; HASH_LEN]> = SyncCell::new([0u8; HASH_LEN]);
static DRBG_COUNTER: SyncCell<u64> = SyncCell::new(0);
static DRBG_SEEDED: AtomicBool = AtomicBool::new(false);
static MAIL_SEQ: SyncCell<u64> = SyncCell::new(0);
static FUSE_BITS: SyncCell<u64> = SyncCell::new(0);
static FUSE_LOCKED: AtomicBool = AtomicBool::new(false);
static UPDATES_DISABLED: AtomicBool = AtomicBool::new(false);
static KEYS_DESTROYED: AtomicBool = AtomicBool::new(false);
static RO_KEYS_DIGEST: SyncCell<[u8; HASH_LEN]> = SyncCell::new([0u8; HASH_LEN]);
static RO_KEYS_INITIALIZED: AtomicBool = AtomicBool::new(false);
static ACTIVE_UPDATE_KEY: SyncCell<[u8; HASH_LEN]> = SyncCell::new([0u8; HASH_LEN]);
static ACTIVE_UPDATE_KEY_SET: AtomicBool = AtomicBool::new(false);
static ROLLBACK_COUNTER: SyncCell<u64> = SyncCell::new(0);

fn compute_ro_keys_digest() -> [u8; HASH_LEN] {
    let mut h = Sha256::new();
    h.update(b"LYNCEX-RO-KEYS-V1");
    h.update(KERNEL_UPDATE_KEY);
    h.update(SEED);
    h.update(CREATOR_KEY);
    h.finalize()
}// compute_ro_keys_digest

fn verify_ro_keys_integrity() -> bool {
    if !RO_KEYS_INITIALIZED.load(Ordering::Acquire) {
        return true;
    }
    let current = compute_ro_keys_digest();
    let expected = unsafe { &*RO_KEYS_DIGEST.get() };
    constant_time_eq(&current, expected)
}// verify_ro_keys_integrity

/// Split NamedKey bytes on literal separator b"00" into up to 4 fields
fn split_named_key<'a>(buf: &'a [u8], out: &mut [&'a [u8]; 4]) -> usize {
    let mut count = 0usize;
    let mut start = 0usize;
    let mut i = 0usize;
    while i + 1 < buf.len() && count < 3 {
        if buf[i] == b'0' && buf[i + 1] == b'0' {
            out[count] = &buf[start..i];
            count += 1;
            i += 2;
            start = i;
        } else {
            i += 1;
        }
    }
    if count < 4 {
        out[count] = &buf[start..];
        count += 1;
    }
    count
}// split_named_key

#[derive(Copy, Clone)]
struct PatrolRegion {
    base: usize,
    len: usize,
    expected_hash: [u8; HASH_LEN],
    active: bool,
}

static PATROL_REGIONS: SyncCell<[PatrolRegion; MAX_PATROL_REGIONS]> = SyncCell::new([
    PatrolRegion { base: 0, len: 0, expected_hash: [0u8; HASH_LEN], active: false };
    MAX_PATROL_REGIONS
]);

fn stream_xor_sha256(key: &[u8], nonce: &[u8], data: &mut [u8]) {
    let mut counter = 0u64;
    let mut offset = 0usize;
    while offset < data.len() {
        let mut h = Sha256::new();
        h.update(SEAL_DOMAIN);
        h.update(key);
        h.update(nonce);
        h.update(&counter.to_le_bytes());
        let mut ks = h.finalize();
        let take = core::cmp::min(HASH_LEN, data.len() - offset);
        for i in 0..take {
            data[offset + i] ^= ks[i];
        }
        zeroize(&mut ks);
        offset += take;
        counter = counter.wrapping_add(1);
    }
}// stream_xor_sha256

#[inline(never)]
fn zeroize(buf: &mut [u8]) {
    for b in buf.iter_mut() {
        unsafe {
            core::ptr::write_volatile(b, 0);
        }
    }
    compiler_fence(Ordering::SeqCst);
}// zeroize

#[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
#[inline(always)]
fn cpuid_leaf(leaf: u32) -> (u32, u32, u32, u32) {
    let eax: u32;
    let ebx: u32;
    let ecx: u32;
    let edx: u32;
    #[cfg(target_arch = "x86_64")]
    unsafe {
        asm!(
            "push rbx",
            "cpuid",
            "mov {ebx_out:e}, ebx",
            "pop rbx",
            inout("eax") leaf => eax,
            ebx_out = out(reg) ebx,
            out("ecx") ecx,
            out("edx") edx,
            options(nomem, preserves_flags)
        );
    }
    #[cfg(target_arch = "x86")]
    unsafe {
        asm!(
            "push ebx",
            "cpuid",
            "mov {ebx_out}, ebx",
            "pop ebx",
            inout("eax") leaf => eax,
            ebx_out = out(reg) ebx,
            out("ecx") ecx,
            out("edx") edx,
            options(nomem, preserves_flags)
        );
    }
    (eax, ebx, ecx, edx)
}// cpuid_leaf

fn compute_hardware_fingerprint() -> [u8; HASH_LEN] {
    let mut h = Sha256::new();
    h.update(HWFP_DOMAIN);
    h.update(SEED);

    #[cfg(any(target_arch = "riscv32", target_arch = "riscv64"))]
    unsafe {
        let mvendorid: usize;
        let marchid: usize;
        let mimpid: usize;
        let mhartid: usize;
        asm!("csrr {0}, mvendorid", out(reg) mvendorid, options(nomem, nostack));
        asm!("csrr {0}, marchid", out(reg) marchid, options(nomem, nostack));
        asm!("csrr {0}, mimpid", out(reg) mimpid, options(nomem, nostack));
        asm!("csrr {0}, mhartid", out(reg) mhartid, options(nomem, nostack));
        h.update(&(mvendorid as u64).to_le_bytes());
        h.update(&(marchid as u64).to_le_bytes());
        h.update(&(mimpid as u64).to_le_bytes());
        h.update(&(mhartid as u64).to_le_bytes());
    }

    #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
    {
        let (l0a, l0b, l0c, l0d) = cpuid_leaf(0);
        h.update(&l0a.to_le_bytes());
        h.update(&l0b.to_le_bytes());
        h.update(&l0c.to_le_bytes());
        h.update(&l0d.to_le_bytes());
        if l0a >= 1 {
            let (l1a, l1b, l1c, l1d) = cpuid_leaf(1);
            h.update(&l1a.to_le_bytes());
            h.update(&l1b.to_le_bytes());
            h.update(&l1c.to_le_bytes());
            h.update(&l1d.to_le_bytes());
        }
    }

    #[cfg(target_arch = "aarch64")]
    unsafe {
        let midr: u64;
        let mpidr: u64;
        asm!("mrs {0}, midr_el1", out(reg) midr, options(nomem, nostack));
        asm!("mrs {0}, mpidr_el1", out(reg) mpidr, options(nomem, nostack));
        h.update(&midr.to_le_bytes());
        h.update(&mpidr.to_le_bytes());
    }

    #[cfg(target_arch = "arm")]
    unsafe {
        let midr: u32;
        asm!("mrc p15, 0, {0}, c0, c0, 0", out(reg) midr, options(nomem, nostack));
        h.update(&midr.to_le_bytes());
    }

    h.finalize()
}// compute_hardware_fingerprint

fn derive_device_key() -> [u8; HASH_LEN] {
    let mut fp = compute_hardware_fingerprint();
    let mut msg = [0u8; 16 + HASH_LEN];
    msg[..DEVKEY_DOMAIN.len()].copy_from_slice(DEVKEY_DOMAIN);
    msg[DEVKEY_DOMAIN.len()..].copy_from_slice(&fp);
    let key = hmac_sha256(KERNEL_UPDATE_KEY, &msg);
    zeroize(&mut fp);
    zeroize(&mut msg);
    key
}// derive_device_key

#[inline(always)]
fn get_cpu_timer_cycles() -> u64 {
    #[cfg(any(target_arch = "x86", target_arch = "x86_64"))]
    unsafe {
        let low: u32;
        let high: u32;
        asm!("rdtsc", out("eax") low, out("edx") high, options(nomem, nostack));
        ((high as u64) << 32) | (low as u64)
    }// unsafe

    #[cfg(target_arch = "aarch64")]
    unsafe {
        let val: u64;
        asm!("mrs {0}, cntvct_el0", out(reg) val, options(nomem, nostack));
        val
    }// unsafe

    #[cfg(target_arch = "arm")]
    unsafe {
        let val: u32;
        asm!("mrc p15, 0, {0}, c9, c13, 0", out(reg) val, options(nomem, nostack));
        val as u64
    }// unsafe

    #[cfg(target_arch = "riscv64")]
    unsafe {
        let val: u64;
        asm!("rdtime {0}", out(reg) val, options(nomem, nostack));
        val
    }// unsafe

    #[cfg(target_arch = "riscv32")]
    unsafe {
        let mut low: u32;
        let mut high: u32;
        let mut high_recheck: u32;
        loop {
            asm!("rdtimeh {0}", out(reg) high, options(nomem, nostack));
            asm!("rdtime {0}", out(reg) low, options(nomem, nostack));
            asm!("rdtimeh {0}", out(reg) high_recheck, options(nomem, nostack));
            if high == high_recheck {
                break;
            }// if
        }// loop
        ((high as u64) << 32) | (low as u64)
    }// unsafe

    #[cfg(not(any(target_arch = "x86", target_arch = "x86_64", target_arch = "arm", target_arch = "aarch64", target_arch = "riscv32", target_arch = "riscv64")))]
    {
        0u64
    }
}// get_cpu_timer_cycle

#[inline(always)]
fn get_hardware_info(out: &mut u64) -> bool {
    #[cfg(target_arch = "x86_64")]
    unsafe {
        let val: u64;
        let success: u8;
        asm!(
            "rdrand {0}",
            "setc {1}",
            out(reg) val,
            out(reg_byte) success,
            options(nomem, nostack)
        );
        if success == 1 {
            *out = val;
            return true;
        }
        false
    }// unsafe

    #[cfg(target_arch = "x86")]
    unsafe {
        let low: u32;
        let high: u32;
        let success1: u8;
        let success2: u8;
        asm!(
            "rdrand {0}",
            "setc {1}",
            out(reg) low,
            out(reg_byte) success1,
            options(nomem, nostack)
        );
        asm!(
            "rdrand {0}",
            "setc {1}",
            out(reg) high,
            out(reg_byte) success2,
            options(nomem, nostack)
        );
        if success1 == 1 && success2 == 1 {
            *out = ((high as u64) << 32) | (low as u64);
            return true;
        }// if
        false
    }// unsafe

    #[cfg(target_arch = "aarch64")]
    unsafe {
        let val: u64;
        asm!("mrs {0}, s3_3_c2_c4_0", out(reg) val, options(nomem, nostack));
        if val != 0 {
            *out = val;
            return true;
        }// if
        false
    } // unsafe

    #[cfg(not(any(target_arch = "x86", target_arch = "x86_64", target_arch = "aarch64")))]
    {
        let _ = out;
        false
    }
}// get_hardware_info

fn get_random_number() -> u64 {
    let mut hw_rand = 0u64;
    if get_hardware_info(&mut hw_rand) {
        return hw_rand;
    }// if
    let cycles = get_cpu_timer_cycles();
    if SEED.is_empty() && cycles == 0 {
        return 0;
    }// if
    unsafe {
        let state = &mut *DRBG_STATE.get();
        let counter = &mut *DRBG_COUNTER.get();
        if !DRBG_SEEDED.load(Ordering::Acquire) {
            let mut init = Sha256::new();
            init.update(SEED);
            init.update(&cycles.to_le_bytes());
            *state = init.finalize();
            DRBG_SEEDED.store(true, Ordering::Release);
        }// if
        *counter = counter.wrapping_add(1);
        let mut h = Sha256::new();
        h.update(state);
        h.update(&counter.to_le_bytes());
        h.update(&cycles.to_le_bytes());
        let block = h.finalize();
        *state = block;
        u64::from_le_bytes([
            block[0], block[1], block[2], block[3],
            block[4], block[5], block[6], block[7],
        ])
    }// unsafe
}// get_random_number

fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }// if
    let mut diff = 0u8;
    for (x, y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }// for
    diff == 0
}// constant_time_eq

fn hex_nibble(c: u8) -> Option<u8> {
    match c {
        b'0'..=b'9' => Some(c - b'0'),
        b'a'..=b'f' => Some(c - b'a' + 10),
        b'A'..=b'F' => Some(c - b'A' + 10),
        _ => None,
    }// match
}// hex_nibble

fn parse_malware_list() {
    let bytes = MALWARE_RAW.as_bytes();
    let mut i = 0;
    let mut count = 0;
    let mut in_comment = false;
    while i < bytes.len() && count < MAX_MALWARE_ENTRIES {
        if in_comment {
            if i + 1 < bytes.len() && bytes[i] == b'*' && bytes[i + 1] == b'/' {
                in_comment = false;
                i += 2;
            } else {
                i += 1;
            }// if
            continue;
        }// if
        if i + 1 < bytes.len() && bytes[i] == b'/' && bytes[i + 1] == b'*' {
            in_comment = true;
            i += 2;
            continue;
        }// if
        if bytes[i] == b'\n' || bytes[i] == b'\r' || bytes[i] == b' ' || bytes[i] == b'\t' {
            i += 1;
            continue;
        }// if
        if i + 64 <= bytes.len() {
            let mut valid = true;
            let mut digest = [0u8; HASH_LEN];
            for j in 0..32 {
                let high = hex_nibble(bytes[i + j * 2]);
                let low = hex_nibble(bytes[i + j * 2 + 1]);
                match (high, low) {
                    (Some(h), Some(l)) => digest[j] = (h << 4) | l,
                    _ => {
                        valid = false;
                        break;
                    }// default
                }// match
            }// for
            if valid {
                unsafe {
                    (*MALWARE_DB.get())[count] = digest;
                }// unsafe
                count += 1;
                i += 64;
                continue;
            }// valid
        }// bytes.len
        i += 1;
    }// while
    MALWARE_COUNT.store(count, Ordering::Release);
}// parse_malware_list

struct Sha256 {
    state: [u32; 8],
    count: u64,
    buffer: [u8; 64],
} // sha256

impl Sha256 {
    const K: [u32; 64] = [
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    ];

    fn new() -> Self {
        Self {
            state: [
                0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
            ],
            count: 0,
            buffer: [0; 64],
        }// self
    }// new

    fn transform(&mut self, chunk: &[u8; 64]) {
        let mut w = [0u32; 64];
        for i in 0..16 {
            w[i] = u32::from_be_bytes([
                chunk[i * 4], chunk[i * 4 + 1], chunk[i * 4 + 2], chunk[i * 4 + 3],
            ]);
        }// for
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16].wrapping_add(s0).wrapping_add(w[i - 7]).wrapping_add(s1);
        }// for
        let mut a = self.state[0];
        let mut b = self.state[1];
        let mut c = self.state[2];
        let mut d = self.state[3];
        let mut e = self.state[4];
        let mut f = self.state[5];
        let mut g = self.state[6];
        let mut h = self.state[7];
        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ (!e & g);
            let temp1 = h.wrapping_add(s1).wrapping_add(ch).wrapping_add(Self::K[i]).wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let temp2 = s0.wrapping_add(maj);
            h = g;
            g = f;
            f = e;
            e = d.wrapping_add(temp1);
            d = c;
            c = b;
            b = a;
            a = temp1.wrapping_add(temp2);
        }// for
        self.state[0] = self.state[0].wrapping_add(a);
        self.state[1] = self.state[1].wrapping_add(b);
        self.state[2] = self.state[2].wrapping_add(c);
        self.state[3] = self.state[3].wrapping_add(d);
        self.state[4] = self.state[4].wrapping_add(e);
        self.state[5] = self.state[5].wrapping_add(f);
        self.state[6] = self.state[6].wrapping_add(g);
        self.state[7] = self.state[7].wrapping_add(h);
    }// transform

    fn update(&mut self, mut data: &[u8]) {
        let mut idx = (self.count % 64) as usize;
        self.count += data.len() as u64;
        if idx > 0 {
            let take = core::cmp::min(data.len(), 64 - idx);
            self.buffer[idx..idx + take].copy_from_slice(&data[..take]);
            idx += take;
            data = &data[take..];
            if idx == 64 {
                let chunk = self.buffer;
                self.transform(&chunk);
            }// if
        }// if
        while data.len() >= 64 {
            let mut chunk = [0u8; 64];
            chunk.copy_from_slice(&data[..64]);
            self.transform(&chunk);
            data = &data[64..];
        }// while
        if !data.is_empty() {
            self.buffer[..data.len()].copy_from_slice(data);
        }// if
    }// update
    fn finalize(mut self) -> [u8; 32] {
        let bit_len = self.count * 8;
        let idx = (self.count % 64) as usize;
        self.buffer[idx] = 0x80;
        for b in &mut self.buffer[idx + 1..] {
            *b = 0;
        }// for
        if idx >= 56 {
            let chunk = self.buffer;
            self.transform(&chunk);
            self.buffer = [0u8; 64];
        }// if
        self.buffer[56..64].copy_from_slice(&bit_len.to_be_bytes());
        let chunk = self.buffer;
        self.transform(&chunk);
        let mut out = [0u8; 32];
        for (i, word) in self.state.iter().enumerate() {
            out[i * 4..i * 4 + 4].copy_from_slice(&word.to_be_bytes());
        }// for
        out
    }// finalize
}// sha256

fn hmac_sha256(key: &[u8], msg: &[u8]) -> [u8; 32] {
    let mut k_block = [0u8; 64];
    if key.len() > 64 {
        let mut kh = Sha256::new();
        kh.update(key);
        let digest = kh.finalize();
        k_block[..32].copy_from_slice(&digest);
    } else {
        k_block[..key.len()].copy_from_slice(key);
    }
    let mut ipad = [0x36u8; 64];
    let mut opad = [0x5cu8; 64];
    for i in 0..64 {
        ipad[i] ^= k_block[i];
        opad[i] ^= k_block[i];
    }
    let mut inner = Sha256::new();
    inner.update(&ipad);
    inner.update(msg);
    let mut inner_hash = inner.finalize();
    let mut outer = Sha256::new();
    outer.update(&opad);
    outer.update(&inner_hash);
    let out = outer.finalize();
    zeroize(&mut k_block);
    zeroize(&mut ipad);
    zeroize(&mut opad);
    zeroize(&mut inner_hash);
    out
}// hmac_sha256

static PRIVATE_BUFFER: SyncCell<[u8; MAX_PAYLOAD_SIZE]> = SyncCell::new([0u8; MAX_PAYLOAD_SIZE]);

fn security_panic(mail_ptr: *mut Mail) -> ! {
    unsafe {
        zeroize(&mut *PRIVATE_BUFFER.get());
        zeroize(&mut *ACTIVE_SSH_KEY.get());
        zeroize(&mut *DRBG_STATE.get());
    }
    ACTIVE_SSH_KEY_LEN.store(0, Ordering::Release);
    SSH_KEY_ACTIVE.store(false, Ordering::Release);
    IS_AUTHENTICATED.store(false, Ordering::Release);
    if !mail_ptr.is_null() {
        unsafe {
            core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).status), STATUS_PANIC);
        }
    }
    compiler_fence(Ordering::SeqCst);
    loop {
        #[cfg(target_arch = "x86_64")]
        unsafe { asm!("hlt", options(nomem, nostack)) };
        #[cfg(target_arch = "aarch64")]
        unsafe { asm!("wfi", options(nomem, nostack)) };
        #[cfg(any(target_arch = "riscv32", target_arch = "riscv64"))]
        unsafe { asm!("wfi", options(nomem, nostack)) };
    }// loop
}// security_panic

pub fn trap_handler(mail_ptr: *mut Mail) {
    if mail_ptr.is_null() {
        return;
    }
    if !verify_ro_keys_integrity() {
        security_panic(mail_ptr);
    }
    let req = unsafe { core::ptr::read_volatile(core::ptr::addr_of!((*mail_ptr).request)) };
    let payload_len = unsafe { core::ptr::read_volatile(core::ptr::addr_of!((*mail_ptr).payload_len)) } as usize;
    if payload_len > MAX_PAYLOAD_SIZE {
        unsafe {
            core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).status), STATUS_ERR_PAYLOAD_OVERSIZED);
            core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).request), 0);
        }
        compiler_fence(Ordering::SeqCst);
        return;
    }

    let safe_slice = unsafe {
        let buf_ptr = (*PRIVATE_BUFFER.get()).as_mut_ptr();
        let payload_ptr = core::ptr::addr_of!((*mail_ptr).payload) as *const u8;
        core::ptr::copy_nonoverlapping(payload_ptr, buf_ptr, payload_len);
        core::slice::from_raw_parts(buf_ptr, payload_len)
    };

    let mut status = STATUS_SUCCESS;

    match req {
        1 => {
            let mut hasher = Sha256::new();
            hasher.update(safe_slice);
            let h = hasher.finalize();
            unsafe {
                core::ptr::copy_nonoverlapping(h.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8, HASH_LEN);
            }
        }// get hash
        2 => {
            let rnd = get_random_number();
            if rnd != 0 {
                unsafe {
                    core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).random), rnd);
                }
            } else {
                status = STATUS_ERR_RANDOM_FAILED;
            }
        }// get random
        3 => {
            if KERNEL_UPDATE_KEY.is_empty() {
                status = STATUS_ERR_SIG_MISMATCH;
            } else {
                let mut digest = hmac_sha256(KERNEL_UPDATE_KEY, safe_slice);
                let sig_len = unsafe { core::ptr::read_volatile(core::ptr::addr_of!((*mail_ptr).signature_len)) } as usize;
                if sig_len < HASH_LEN || sig_len > 64 {
                    status = STATUS_ERR_SIG_MISMATCH;
                } else {
                    let mut given_sig = [0u8; 64];
                    unsafe {
                        core::ptr::copy_nonoverlapping(core::ptr::addr_of!((*mail_ptr).signature) as *const u8, given_sig.as_mut_ptr(), sig_len);
                    }
                    if constant_time_eq(&digest, &given_sig[..HASH_LEN]) {
                        status = STATUS_SUCCESS;
                    } else {
                        status = STATUS_ERR_SIG_MISMATCH;
                    }
                    zeroize(&mut given_sig);
                }
                zeroize(&mut digest);
            }
        }// check signature
        4 => {
            let mut hasher = Sha256::new();
            hasher.update(safe_slice);
            let file_hash = hasher.finalize();
            let count = MALWARE_COUNT.load(Ordering::Acquire);
            let mut is_found = false;
            for i in 0..count {
                let db_hash = unsafe { &(*MALWARE_DB.get())[i] };
                if constant_time_eq(&file_hash, db_hash) {
                    is_found = true;
                    break;
                }
            }
            if is_found {
                status = STATUS_MALWARE_DETECTED;
            } else {
                status = STATUS_SUCCESS;
            }
        }// is malware
        5 => {
            let failures = unsafe { &mut *AUTH_FAILURES.get() };
            if *failures >= MAX_AUTH_FAILURES {
                IS_AUTHENTICATED.store(false, Ordering::Release);
                status = STATUS_ERR_AUTH_FAILED;
            } else {
                let mut diff = 0u8;
                let matched = if safe_slice.len() != CREATOR_KEY.len() || SEED.is_empty() || CREATOR_KEY.is_empty() {
                    false
                } else {
                    for i in 0..safe_slice.len() {
                        let seed_byte = SEED[i % SEED.len()];
                        let expected_plain = CREATOR_KEY[i] ^ seed_byte;
                        diff |= safe_slice[i] ^ expected_plain;
                    }
                    diff == 0
                };
                if matched {
                    *failures = 0;
                    IS_AUTHENTICATED.store(true, Ordering::Release);
                    status = STATUS_SUCCESS;
                } else {
                    *failures = failures.saturating_add(1);
                    IS_AUTHENTICATED.store(false, Ordering::Release);
                    unsafe {
                        zeroize(&mut *ACTIVE_SSH_KEY.get());
                    }
                    ACTIVE_SSH_KEY_LEN.store(0, Ordering::Release);
                    SSH_KEY_ACTIVE.store(false, Ordering::Release);
                    status = STATUS_ERR_AUTH_FAILED;
                }
            }
        }// validate creds
        6 => {
            if !IS_AUTHENTICATED.load(Ordering::Acquire) {
                status = STATUS_ERR_AUTH_FAILED;
            } else if payload_len <= SSH_KEY_LEN && payload_len > 0 {
                unsafe {
                    let key_buf = &mut *ACTIVE_SSH_KEY.get();
                    *key_buf = [0u8; SSH_KEY_LEN];
                    key_buf[..payload_len].copy_from_slice(safe_slice);
                }
                ACTIVE_SSH_KEY_LEN.store(payload_len, Ordering::Release);
                SSH_KEY_ACTIVE.store(true, Ordering::Release);
                status = STATUS_SUCCESS;
            } else {
                status = STATUS_ERR_PAYLOAD_OVERSIZED;
            }
        }// 6
        7 => {
            if !IS_AUTHENTICATED.load(Ordering::Acquire) {
                status = STATUS_ERR_AUTH_FAILED;
            } else if SSH_KEY_ACTIVE.load(Ordering::Acquire) {
                let key_len = ACTIVE_SSH_KEY_LEN.load(Ordering::Acquire);
                if key_len == 0 || key_len > SSH_KEY_LEN {
                    status = STATUS_ERR_AUTH_FAILED;
                } else {
                    unsafe {
                        let dest_ptr = core::ptr::addr_of_mut!((*mail_ptr).payload) as *mut u8;
                        let src_ptr = (*ACTIVE_SSH_KEY.get()).as_ptr();
                        core::ptr::copy_nonoverlapping(src_ptr, dest_ptr, key_len);
                        core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).payload_len), key_len as u32);
                    }
                    status = STATUS_SUCCESS;
                }
            } else {
                status = STATUS_ERR_AUTH_FAILED;
            }
        }// 7
        CMD_GET_HW_FINGERPRINT => {
            let fp = compute_hardware_fingerprint();
            unsafe {
                core::ptr::copy_nonoverlapping(fp.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8, HASH_LEN);
            }
            status = STATUS_SUCCESS;
        }// get hardware fingerprint
        CMD_SECURE_MSG => {
            if KERNEL_UPDATE_KEY.is_empty() {
                status = STATUS_ERR_AUTH_FAILED;
            } else if safe_slice.len() < 8 {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let sig_len = unsafe { core::ptr::read_volatile(core::ptr::addr_of!((*mail_ptr).signature_len)) } as usize;
                if sig_len < HASH_LEN || sig_len > 64 {
                    status = STATUS_ERR_SIG_MISMATCH;
                } else {
                    let seq = u64::from_le_bytes([
                        safe_slice[0], safe_slice[1], safe_slice[2], safe_slice[3],
                        safe_slice[4], safe_slice[5], safe_slice[6], safe_slice[7],
                    ]);
                    let mut device_key = derive_device_key();
                    let mut expected_tag = hmac_sha256(&device_key, safe_slice);
                    let mut given_sig = [0u8; 64];
                    unsafe {
                        core::ptr::copy_nonoverlapping(
                            core::ptr::addr_of!((*mail_ptr).signature) as *const u8,
                            given_sig.as_mut_ptr(),
                            sig_len,
                        );
                    }
                    if !constant_time_eq(&expected_tag, &given_sig[..HASH_LEN]) {
                        status = STATUS_ERR_SIG_MISMATCH;
                    } else {
                        let last_seq = unsafe { &mut *MAIL_SEQ.get() };
                        if seq <= *last_seq {
                            status = STATUS_ERR_REPLAY;
                        } else {
                            *last_seq = seq;
                            unsafe {
                                core::ptr::copy_nonoverlapping(
                                    expected_tag.as_ptr(),
                                    core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8,
                                    HASH_LEN,
                                );
                            }
                            status = STATUS_SUCCESS;
                        }
                    }
                    zeroize(&mut given_sig);
                    zeroize(&mut expected_tag);
                    zeroize(&mut device_key);
                }
            }
        }// device-bound authenticated anti-replay message
        CMD_FUSE_BURN => {
            if !IS_AUTHENTICATED.load(Ordering::Acquire) {
                status = STATUS_ERR_AUTH_FAILED;
            } else if FUSE_LOCKED.load(Ordering::Acquire) {
                status = STATUS_ERR_FUSE_LOCKED;
            } else if safe_slice.len() != 8 {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let burn_mask = u64::from_le_bytes([
                    safe_slice[0], safe_slice[1], safe_slice[2], safe_slice[3],
                    safe_slice[4], safe_slice[5], safe_slice[6], safe_slice[7],
                ]);
                let fuses = unsafe { &mut *FUSE_BITS.get() };
                *fuses |= burn_mask;
                if (*fuses & FUSE_LOCK_BIT) != 0 {
                    FUSE_LOCKED.store(true, Ordering::Release);
                }
                let out_bytes = fuses.to_le_bytes();
                unsafe {
                    core::ptr::copy_nonoverlapping(out_bytes.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8, 8);
                }
                status = STATUS_SUCCESS;
            }
        }// software OTP fuse burn (0 -> 1 only)
        CMD_FUSE_READ => {
            let fuses = unsafe { *FUSE_BITS.get() };
            let out_bytes = fuses.to_le_bytes();
            #[allow(unused_mut)]
            let mut hw_caps = 0u8;
            #[cfg(feature = "efuses")]
            { hw_caps |= 0x01; }
            #[cfg(feature = "rpmb")]
            { hw_caps |= 0x02; }
            unsafe {
                let mut tmp = [0u8; HASH_LEN];
                tmp[..8].copy_from_slice(&out_bytes);
                let rb = (*ROLLBACK_COUNTER.get()).to_le_bytes();
                tmp[8..16].copy_from_slice(&rb);
                tmp[16] = hw_caps;
                core::ptr::copy_nonoverlapping(tmp.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8, HASH_LEN);
            }
            status = STATUS_SUCCESS;
        }// read software OTP fuses + rollback counter
        CMD_SEAL_DATA => {
            if KERNEL_UPDATE_KEY.is_empty() || payload_len == 0 || payload_len > MAX_PAYLOAD_SIZE - 8 {
                status = STATUS_ERR_PAYLOAD_OVERSIZED;
            } else {
                let nonce_val = get_random_number();
                if nonce_val == 0 {
                    status = STATUS_ERR_RANDOM_FAILED;
                } else {
                    let nonce = nonce_val.to_le_bytes();
                    let mut device_key = derive_device_key();
                    let mut out_buf = [0u8; MAX_PAYLOAD_SIZE];
                    out_buf[..8].copy_from_slice(&nonce);
                    out_buf[8..8 + payload_len].copy_from_slice(safe_slice);
                    stream_xor_sha256(&device_key, &nonce, &mut out_buf[8..8 + payload_len]);
                    let total_len = 8 + payload_len;
                    let mut tag = hmac_sha256(&device_key, &out_buf[..total_len]);
                    unsafe {
                        core::ptr::copy_nonoverlapping(out_buf.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).payload) as *mut u8, total_len);
                        core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).payload_len), total_len as u32);
                        core::ptr::copy_nonoverlapping(tag.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).hash) as *mut u8, HASH_LEN);
                    }
                    zeroize(&mut out_buf[..total_len]);
                    zeroize(&mut tag);
                    zeroize(&mut device_key);
                    status = STATUS_SUCCESS;
                }
            }
        }// Encrypt-then-MAC for encrypted data partition
        CMD_UNSEAL_DATA => {
            if KERNEL_UPDATE_KEY.is_empty() || safe_slice.len() < 9 {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let mut device_key = derive_device_key();
                let mut expected_tag = hmac_sha256(&device_key, safe_slice);
                let mut given_tag = [0u8; HASH_LEN];
                unsafe {
                    core::ptr::copy_nonoverlapping(core::ptr::addr_of!((*mail_ptr).hash) as *const u8, given_tag.as_mut_ptr(), HASH_LEN);
                }
                if !constant_time_eq(&expected_tag, &given_tag) {
                    status = STATUS_ERR_SIG_MISMATCH;
                } else {
                    let pt_len = safe_slice.len() - 8;
                    let mut pt_buf = [0u8; MAX_PAYLOAD_SIZE];
                    pt_buf[..pt_len].copy_from_slice(&safe_slice[8..]);
                    stream_xor_sha256(&device_key, &safe_slice[..8], &mut pt_buf[..pt_len]);
                    unsafe {
                        core::ptr::copy_nonoverlapping(pt_buf.as_ptr(), core::ptr::addr_of_mut!((*mail_ptr).payload) as *mut u8, pt_len);
                        core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).payload_len), pt_len as u32);
                    }
                    zeroize(&mut pt_buf[..pt_len]);
                    status = STATUS_SUCCESS;
                }
                zeroize(&mut given_tag);
                zeroize(&mut expected_tag);
                zeroize(&mut device_key);
            }
        }// verify HMAC then decrypt data partition block
        CMD_REGISTER_PATROL => {
            if !IS_AUTHENTICATED.load(Ordering::Acquire) {
                status = STATUS_ERR_AUTH_FAILED;
            } else if safe_slice.len() != 16 {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let base = u64::from_le_bytes([
                    safe_slice[0], safe_slice[1], safe_slice[2], safe_slice[3],
                    safe_slice[4], safe_slice[5], safe_slice[6], safe_slice[7],
                ]) as usize;
                let len = u64::from_le_bytes([
                    safe_slice[8], safe_slice[9], safe_slice[10], safe_slice[11],
                    safe_slice[12], safe_slice[13], safe_slice[14], safe_slice[15],
                ]) as usize;
                if base == 0 || len == 0 || base.checked_add(len).is_none() {
                    status = STATUS_ERR_INVALID_CMD;
                } else {
                    let regions = unsafe { &mut *PATROL_REGIONS.get() };
                    let mut placed = false;
                    for r in regions.iter_mut() {
                        if !r.active {
                            let slice = unsafe { core::slice::from_raw_parts(base as *const u8, len) };
                            let mut h = Sha256::new();
                            h.update(slice);
                            r.base = base;
                            r.len = len;
                            r.expected_hash = h.finalize();
                            r.active = true;
                            placed = true;
                            break;
                        }
                    }
                    status = if placed { STATUS_SUCCESS } else { STATUS_ERR_PATROL_FULL };
                }
            }
        }// register userspace or partition region for continuous integrity patrol
        CMD_VERIFY_NAMEDKEY => {
            /* payload: old_named_key_len(u16 LE) || old_named_key || new_named_key */
            if safe_slice.len() < 4 {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let old_len = u16::from_le_bytes([safe_slice[0], safe_slice[1]]) as usize;
                if 2 + old_len >= safe_slice.len() {
                    status = STATUS_ERR_INVALID_CMD;
                } else {
                    let old_buf = &safe_slice[2..2 + old_len];
                    let new_buf = &safe_slice[2 + old_len..];
                    let mut old_fields: [&[u8]; 4] = [&[]; 4];
                    let mut new_fields: [&[u8]; 4] = [&[]; 4];
                    let oc = split_named_key(old_buf, &mut old_fields);
                    let nc = split_named_key(new_buf, &mut new_fields);
                    let mut matches = 0u32;
                    let limit = core::cmp::min(oc, nc);
                    for i in 0..limit {
                        if !old_fields[i].is_empty() && constant_time_eq(old_fields[i], new_fields[i]) {
                            matches += 1;
                        }
                    }
                    if matches >= 2 {
                        status = STATUS_SUCCESS;
                    } else {
                        status = STATUS_ERR_AUTH_FAILED;
                    }
                }
            }
        }// verify at least 2 of 4 NamedKey fields match
        CMD_SOS_UPDATE => {
            if !IS_AUTHENTICATED.load(Ordering::Acquire) {
                status = STATUS_ERR_AUTH_FAILED;
            } else if safe_slice.is_empty() {
                status = STATUS_ERR_INVALID_CMD;
            } else {
                let opt = safe_slice[0];
                match opt {
                    SOS_OPT_REPLACE_KEY => {
                        if UPDATES_DISABLED.load(Ordering::Acquire) {
                            status = STATUS_ERR_UPDATES_DISABLED;
                        } else if safe_slice.len() < 1 + HASH_LEN {
                            status = STATUS_ERR_INVALID_CMD;
                        } else {
                            unsafe {
                                let k = &mut *ACTIVE_UPDATE_KEY.get();
                                zeroize(k);
                                k.copy_from_slice(&safe_slice[1..1 + HASH_LEN]);
                            }
                            ACTIVE_UPDATE_KEY_SET.store(true, Ordering::Release);
                            KEYS_DESTROYED.store(false, Ordering::Release);
                            status = STATUS_SUCCESS;
                        }
                    }
                    SOS_OPT_ROLLBACK => {
                        let rb = unsafe { &mut *ROLLBACK_COUNTER.get() };
                        *rb = rb.saturating_add(1);
                        status = STATUS_SUCCESS;
                    }
                    SOS_OPT_DISABLE_UPDATES => {
                        UPDATES_DISABLED.store(true, Ordering::Release);
                        let fuses = unsafe { &mut *FUSE_BITS.get() };
                        *fuses |= FUSE_DISABLE_UPDATES_BIT;
                        status = STATUS_SUCCESS;
                    }
                    SOS_OPT_KILLSWITCH => {
                        /* Destroy all active keys in RAM and reseed DRBG */
                        UPDATES_DISABLED.store(true, Ordering::Release);
                        KEYS_DESTROYED.store(true, Ordering::Release);
                        ACTIVE_UPDATE_KEY_SET.store(false, Ordering::Release);
                        IS_AUTHENTICATED.store(false, Ordering::Release);
                        SSH_KEY_ACTIVE.store(false, Ordering::Release);
                        unsafe {
                            zeroize(&mut *ACTIVE_UPDATE_KEY.get());
                            zeroize(&mut *ACTIVE_SSH_KEY.get());
                            zeroize(&mut *DRBG_STATE.get());
                        }
                        DRBG_SEEDED.store(false, Ordering::Release);
                        let _ = get_random_number();
                        status = STATUS_SUCCESS;
                    }
                    _ => {
                        status = STATUS_ERR_INVALID_CMD;
                    }
                }
            }
        }// SOS failsafe update commands
        _ => {
            status = STATUS_ERR_INVALID_CMD;
        }
    }

    if payload_len > 0 {
        unsafe {
            let buf_ptr = (*PRIVATE_BUFFER.get()).as_mut_ptr();
            zeroize(core::slice::from_raw_parts_mut(buf_ptr, payload_len));
        }
    }

    unsafe {
        core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).status), status);
        core::ptr::write_volatile(core::ptr::addr_of_mut!((*mail_ptr).request), 0);
    }
    compiler_fence(Ordering::SeqCst);
}// trap_handler

#[no_mangle]
pub extern "C" fn boot_neo(mailbox_addr: usize, kernel_base: usize, kernel_len: usize, expected_kernel_hash: *const u8) -> ! {
    let mail_ptr = mailbox_addr as *mut Mail;
    if mail_ptr.is_null() || kernel_base == 0 || kernel_len == 0 || expected_kernel_hash.is_null()
        || kernel_base.checked_add(kernel_len).is_none()
    {
        security_panic(mail_ptr);
    }
    let exp_hash = unsafe { core::slice::from_raw_parts(expected_kernel_hash, HASH_LEN) };
    let kernel_slice = unsafe { core::slice::from_raw_parts(kernel_base as *const u8, kernel_len) };
    let mut hasher = Sha256::new();
    hasher.update(kernel_slice);
    let current_kernel_hash = hasher.finalize();
    if !constant_time_eq(&current_kernel_hash, exp_hash) {
        security_panic(mail_ptr);
    }
    unsafe {
        *RO_KEYS_DIGEST.get() = compute_ro_keys_digest();
    }
    RO_KEYS_INITIALIZED.store(true, Ordering::Release);
    parse_malware_list();
    let mut patrol_counter = 0u32;
    const PATROL_LIMIT: u32 = 25_000;
    loop {
        compiler_fence(Ordering::SeqCst);
        let req = unsafe { core::ptr::read_volatile(core::ptr::addr_of!((*mail_ptr).request)) };
        if req != 0 {
            trap_handler(mail_ptr);
        }
        patrol_counter = patrol_counter.wrapping_add(1);
        if patrol_counter >= PATROL_LIMIT {
            patrol_counter = 0;
            let mut patrol_hasher = Sha256::new();
            let ro_slice = unsafe { core::slice::from_raw_parts(kernel_base as *const u8, kernel_len) };
            patrol_hasher.update(ro_slice);
            if !constant_time_eq(&patrol_hasher.finalize(), exp_hash) {
                security_panic(mail_ptr);
            }
            let regions = unsafe { &*PATROL_REGIONS.get() };
            for r in regions.iter() {
                if r.active {
                    let mut rh = Sha256::new();
                    let r_slice = unsafe { core::slice::from_raw_parts(r.base as *const u8, r.len) };
                    rh.update(r_slice);
                    if !constant_time_eq(&rh.finalize(), &r.expected_hash) {
                        security_panic(mail_ptr);
                    }
                }
            }
        }
        core::hint::spin_loop();
    }
}// boot_neo

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    loop {
        core::hint::spin_loop();
    }// loop
}// panic
