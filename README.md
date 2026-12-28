
[![GPLv2 License](https://img.shields.io/badge/%20GPL%20v2-red?logo=gnu)](https://opensource.org/licenses/)
[![Linux Compatible](https://img.shields.io/badge/%20Linux%20Compatible-blue?logo=linux)](docs/antartica.md)
[![ARM](https://img.shields.io/badge/%20Arm%20-lightgreen?logo=arm)](docs/config.md)
[![RISCV](https://img.shields.io/badge/%20RISCV%20-lightblue?logo=riscv)](docs/config.md)
[![X86](https://img.shields.io/badge/%20X86%20-lightpink?logo=gnome-terminal)](docs/config.md)
[![C](https://img.shields.io/badge/C%20Language%20-green?logo=c)](https://en.wikipedia.org/wiki/C_(programming_language))
[![C](https://img.shields.io/badge/Rust%20Language%20-yellow?logo=rust)](https://rust-lang.org/)

# Lyncex Kernel

A lightweight kernel focused on security and compatibility


## Features

- Neo, a secure hypervisor for security operations
- Private Kcalls and SIDs, for improved security
- Antartica, a linux compatibility screen
- Microkernel arch, for isolation
- No reboot kernel updates
- A/B updates
- Less than 300kb
- Support for ARM, X86 and RISCV in 32 and 64 bit
- POSIX compliant
- Debug builtin shell, for debugging at boot
- Malware detection, via neo with a common malware hashes list
- Modules, support for linux and own modules
- KASLR, rolling-salt private function hashing (`NOTFOUND_MAGIC`), strict per-GID IPC/kcall/pkcall matrix
- Hardware fingerprinting, device-bound HMAC-SHA256 anti-replay comms, software OTP fuses, Encrypt-then-MAC sealed partition
- NamedKey SOS recovery updates (`scripts/c/create_special_update.c`), bootloop protection, SSP canary, monotonic `securelevel`, `pledge`, and audit ring
- Three partition security levels (`secure`, `normal`, `permissive`) & structured loggers (`kernellog`, `userlog`, `showlogs`)


## Documentation

[All kernel documentation](docs/README.md)


## Roadmap

- Add windows kernel apps support
- Add more drivers and FS
- Improve (a lot) the documentation


## Contributing

Any contribution is always welcome!
Bugs and features can go via [PRs](https://github.com/BasGame1/kernel/pulls) or [github issues](https://github.com/BasGame1/kernel/issues)
## Support

For support, you can contact me on telegram or email

## Acknowledgements <3

 - [Linux for compatibility](https://github.com/linux)
 - [Android for Neo idea](https://source.android.com/docs/security/features/trusty?hl=es-419)
 - [OSDev for first steps](https://forum.osdev.org)
