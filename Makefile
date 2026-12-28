export PATH := /home/linuxbrew/.linuxbrew/bin:$(PATH)
SHELL := /bin/bash

KNOWN_DISTROS := arch debian ubuntu void manjaro fedora opensuse rocky alpine linux

REQ_DISTRO := $(strip$(DISTRO))
ifeq ($(REQ_DISTRO),)
  REQ_DISTRO := $(firstword$(filter $(KNOWN_DISTROS),$(MAKECMDGOALS)))
endif

CONFIG_ARG :=
ifeq ($(firstword$(MAKECMDGOALS)),config)
  CONFIG_ARG := $(word 2,$(MAKECMDGOALS))
  ifneq ($(CONFIG_ARG),)
    $(eval$(CONFIG_ARG):;@:)
  endif
endif

ifeq ($(firstword$(MAKECMDGOALS)),config)
  ARCH_GOALS :=
else
  ARCH_GOALS := $(MAKECMDGOALS)
endif

ifneq ($(filter x86,$(ARCH_GOALS)),)
  REQ_ARCH := x86
else ifneq ($(filter x86_64,$(ARCH_GOALS)),)
  REQ_ARCH := x86_64
else ifneq ($(filter arm,$(ARCH_GOALS)),)
  REQ_ARCH := arm
else ifneq ($(filter arm64,$(ARCH_GOALS)),)
  REQ_ARCH := arm64
else ifneq ($(filter riscv,$(ARCH_GOALS)),)
  REQ_ARCH := riscv
else ifneq ($(filter riscv64,$(ARCH_GOALS)),)
  REQ_ARCH := riscv64
else ifneq ($(strip$(ARCH)),)
  REQ_ARCH := $(strip$(ARCH))
else ifneq ($(REQ_DISTRO),)
  REQ_ARCH := x86_64
endif

ifneq ($(REQ_DISTRO),)
  UPPER_DISTRO := $(shell echo$(REQ_DISTRO) | tr 'a-z' 'A-Z')
  CFLAGS_DISTRO := -D__FOR_$(UPPER_DISTRO)__
endif

CONFIG_EXPLICIT := $(findstring command line,$(origin CONFIG))

ifneq ($(CONFIG_ARG),)
  CONFIG := $(CONFIG_ARG)
else ifeq ($(firstword$(MAKECMDGOALS)),config)
  CONFIG := default
else ifeq ($(CONFIG_EXPLICIT),)
  ifeq ($(REQ_ARCH),x86)
    CONFIG := default-x86
  else ifeq ($(REQ_ARCH),x86_64)
    CONFIG := default-x86_64
  else ifeq ($(REQ_ARCH),arm)
    CONFIG := default-arm
  else ifeq ($(REQ_ARCH),arm64)
    CONFIG := default-arm64
  else ifeq ($(REQ_ARCH),riscv)
    CONFIG := default-riscv
  else ifeq ($(REQ_ARCH),riscv64)
    CONFIG := default-riscv64
  else
    CONFIG ?= default
  endif
endif

CONFIG_FILE = $(CURDIR)/config/$(CONFIG)
ifeq ($(wildcard$(CONFIG_FILE)),)
  $(error Config file '$(CONFIG_FILE)' does not exist or its not valid)
endif

CFG_RISCV := $(shell grep '^[[:space:]]*RISCV='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')
CFG_ARM   := $(shell grep '^[[:space:]]*ARM='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')
CFG_X86   := $(shell grep '^[[:space:]]*X86='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')
CFG_32BIT := $(shell grep '^[[:space:]]*32BIT='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')

ifneq ($(REQ_ARCH),)
  ifneq ($(CONFIG_EXPLICIT),)
    ifeq ($(REQ_ARCH),x86)
      ifneq ($(strip $(CFG_X86)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but x86 was requested)
      endif
    else ifeq ($(REQ_ARCH),x86_64)
      ifneq ($(strip $(CFG_X86)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but x86_64 was requested)
      endif
    else ifeq ($(REQ_ARCH),riscv)
      ifneq ($(strip $(CFG_RISCV)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but riscv was requested)
      endif
    else ifeq ($(REQ_ARCH),riscv64)
      ifneq ($(strip $(CFG_RISCV)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but riscv64 was requested)
      endif
    else ifeq ($(REQ_ARCH),arm)
      ifneq ($(strip $(CFG_ARM)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but arm was requested)
      endif
    else ifeq ($(REQ_ARCH),arm64)
      ifneq ($(strip $(CFG_ARM)),1)$(error Architecture mismatch: CONFIG='$(CONFIG)' is configured for a different architecture (RISCV=$(CFG_RISCV), ARM=$(CFG_ARM), X86=$(CFG_X86)), but arm64 was requested)
      endif
    endif
  endif
else
  ifeq ($(strip$(CFG_X86)),1)
    ifeq ($(strip$(CFG_32BIT)),1)
      REQ_ARCH := x86
    else
      REQ_ARCH := x86_64
    endif
  else ifeq ($(strip$(CFG_ARM)),1)
    ifeq ($(strip$(CFG_32BIT)),1)
      REQ_ARCH := arm
    else
      REQ_ARCH := arm64
    endif
  else
    ifeq ($(strip$(CFG_32BIT)),0)
      REQ_ARCH := riscv64
    else
      REQ_ARCH := riscv
    endif
  endif
endif

CONFIG_CC := $(shell grep '^[[:space:]]*CC='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')

CONFIG_USE_ANTARTICA := $(shell grep '^[[:space:]]*USE_ANTARTICA='$(CONFIG_FILE) 2>/dev/null | head -n1 | cut -d= -f2 | cut -d' ' -f1 | tr -d '\r')
ifeq ($(strip$(CONFIG_USE_ANTARTICA)),1)
ANTARTICA_DIR = antartica
CFLAGS_ANTARTICA = -D__USE_ANTARTICA__ $(CFLAGS_DISTRO)
else ifneq ($(REQ_DISTRO),)
ANTARTICA_DIR = antartica
CFLAGS_ANTARTICA = -D__USE_ANTARTICA__ $(CFLAGS_DISTRO)
else
ANTARTICA_DIR =
CFLAGS_ANTARTICA =
endif

QEMU ?= 1
QEMU_FLAG :=
ifeq ($(QEMU),1)
  QEMU_FLAG := -D__QEMU__
endif

ifeq ($(REQ_ARCH),x86)
  DEF_CC = gcc -m32
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -m32 -fno-stack-protector -no-pie -D__X86__ -D__32BIT__ $(QEMU_FLAG)$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = i686-unknown-linux-gnu
  LD_ARCH = i386
  LD_ENTRY = _start_x86
  LD_BASE = 0x00100000
else ifeq ($(REQ_ARCH),x86_64)
  DEF_CC = gcc
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -m64 -fno-stack-protector -no-pie -D__X86__ -D__64BIT__ $(QEMU_FLAG)$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = x86_64-unknown-none
  LD_ARCH = i386:x86-64
  LD_ENTRY = _start_x86
  LD_BASE = 0x00100000
else ifeq ($(REQ_ARCH),arm)
  DEF_CC = arm-none-eabi-gcc
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -fno-stack-protector -march=armv7-a -D__ARM__ -D__32BIT__ $(QEMU_FLAG)$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = armv7a-none-eabi
  LD_ARCH = arm
  LD_ENTRY = _start_arm
  LD_BASE = 0x40000000
else ifeq ($(REQ_ARCH),arm64)
  DEF_CC = aarch64-linux-gnu-gcc
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -fno-stack-protector $(QEMU_FLAG) -D__ARM__ -D__64BIT__$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = aarch64-unknown-none-softfloat
  LD_ARCH = aarch64
  LD_ENTRY = _start_arm
  LD_BASE = 0x40000000
else ifeq ($(REQ_ARCH),riscv64)
  DEF_CC = riscv64-unknown-elf-gcc
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -fno-stack-protector -mcmodel=medany -march=rv64gc -mabi=lp64d -D__RISCV__ -D__64BIT__ $(QEMU_FLAG)$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = riscv64gc-unknown-none-elf
  LD_ARCH = riscv
  LD_ENTRY = _start64
  LD_BASE = 0x80000000
else
  # Default: riscv 32
  DEF_CC = riscv64-unknown-elf-gcc
  DEF_CFLAGS = -fcommon -Wall -Wextra -ffreestanding -nostdlib -fno-stack-protector -mcmodel=medany -march=rv32imac_zicsr_zifencei -mabi=ilp32 -D__RISCV__ -D__32BIT__ $(QEMU_FLAG)$(CFLAGS_ANTARTICA)
  DEF_RUST_TARGET = riscv32imc-unknown-none-elf
  LD_ARCH = riscv
  LD_ENTRY = _start
  LD_BASE = 0x80000000
endif

ifneq ($(strip$(CONFIG_CC)),)
  CC = $(strip$(CONFIG_CC))
else ifeq ($(origin CC),default)
  CC = $(DEF_CC)
else
  CC ?= $(DEF_CC)
endif
CONFIG_H = $(CURDIR)/include/gen/config.h
CFLAGS ?= $(DEF_CFLAGS)
CFLAGS += -I$(CURDIR)/include -include$(CONFIG_H)

USE_EFUSES ?= 0
USE_RPMB ?= 0
USE_KASLR ?= 1
USE_FUNC_HASH ?= 1
USE_STRICT_IPC ?= 1
USE_BOOT_PROTECT ?= 1
USE_SSP ?= 0
USE_AUDIT ?= 1
USE_NAMED_KEYS ?= 1
USE_SOS_MESSAGES ?= 1
USE_NEO_PARTITION ?= 1
USE_KILLSWITCH ?= 1
ENFORCE_RO_NEO ?= 1
ENFORCE_TRUSTED_ONLY ?= 1
USE_SU ?= 0
USE_REGISTRY ?= 1
DISABLE_LOG_READER ?= 0
DISABLE_NEO_LOGS ?= 0
DISABLE_DEFAULT_FS_PATHS ?= 0
USE_CUSTOM_FS_PATHS ?= 0
EXP_USE_NETWORK ?= 0
EXP_USE_TPM ?= 0
EXP_USE_EFUSE_HW ?= 0
USE_CHERI ?= 0
USE_NEO_HW_ISOLATION ?= 0
NEO_STRUC_FILE ?= config/neo.struc
USE_EXTERNAL_TRUST_ENGINE ?= 0
PARTITION_LEVEL ?= secure
MAX_BOOTLOOPS ?= 5

NEO_FEATURES :=
ifeq ($(USE_EFUSES),1)
  CFLAGS += -D__HAS_EFUSES__
  NEO_FEATURES += efuses
endif
ifeq ($(USE_RPMB),1)
  CFLAGS += -D__HAS_RPMB__
  NEO_FEATURES += rpmb
endif
ifeq ($(USE_KASLR),1)
  CFLAGS += -D__USE_KASLR__
endif
ifeq ($(USE_FUNC_HASH),1)
  CFLAGS += -D__USE_FUNC_HASH__
endif
ifeq ($(USE_SSP),1)
  CFLAGS := $(filter-out -fno-stack-protector,$(CFLAGS)) -fstack-protector-strong -D__USE_SSP__
endif
ifeq ($(USE_AUDIT),1)
  CFLAGS += -D__USE_AUDIT__
endif
ifeq ($(USE_NAMED_KEYS),1)
  CFLAGS += -D__USE_NAMED_KEYS__
endif
ifeq ($(USE_SOS_MESSAGES),1)
  CFLAGS += -D__USE_SOS_MESSAGES__
endif
ifeq ($(USE_NEO_PARTITION),1)
  CFLAGS += -D__USE_NEO_PARTITION__
  NEO_FEATURES += neo_partition
endif
ifeq ($(USE_KILLSWITCH),1)
  CFLAGS += -D__USE_KILLSWITCH__
endif
ifeq ($(ENFORCE_RO_NEO),1)
  CFLAGS += -D__ENFORCE_RO_NEO__
  NEO_FEATURES += enforce_ro_neo
endif
ifeq ($(ENFORCE_TRUSTED_ONLY),1)
  CFLAGS += -D__ENFORCE_TRUSTED_ONLY__
endif
ifeq ($(USE_SU),1)
  CFLAGS += -D__USE_SU__
endif
ifeq ($(USE_REGISTRY),1)
  CFLAGS += -D__USE_REGISTRY__
endif
ifeq ($(DISABLE_LOG_READER),1)
  CFLAGS += -D__DISABLE_LOG_READER__
endif
ifeq ($(DISABLE_NEO_LOGS),1)
  CFLAGS += -D__DISABLE_NEO_LOGS__
endif
ifeq ($(DISABLE_DEFAULT_FS_PATHS),1)
  CFLAGS += -D__DISABLE_DEFAULT_FS_PATHS__
endif
ifeq ($(USE_CUSTOM_FS_PATHS),1)
  CFLAGS += -D__USE_CUSTOM_FS_PATHS__
endif
ifeq ($(EXP_USE_NETWORK),1)
  CFLAGS += -D__EXP_USE_NETWORK__
endif
ifeq ($(EXP_USE_TPM),1)
  CFLAGS += -D__EXP_USE_TPM__
  NEO_FEATURES += tpm
endif
ifeq ($(EXP_USE_EFUSE_HW),1)
  CFLAGS += -D__EXP_USE_EFUSE_HW__
endif
ifeq ($(USE_CHERI),1)
  CFLAGS += -D__USE_CHERI__
endif
ifeq ($(USE_NEO_HW_ISOLATION),1)
  ifeq ($(wildcard$(NEO_STRUC_FILE)),)
    $(error NEO_STRUC_FILE '$(NEO_STRUC_FILE)' does not exist)
  endif
  CFLAGS += -D__USE_NEO_HW_ISOLATION__ -D__NEO_STRUC_PATH__=\"$(NEO_STRUC_FILE)\"
  NEO_FEATURES += neo_hw_isolation
  ifeq ($(shell grep -E '^[[:space:]]*NO_ENCRYPTION=1'$(NEO_STRUC_FILE) 2>/dev/null),)
  else
    $(warning WARNING:$(NEO_STRUC_FILE) has NO_ENCRYPTION=1 (isolated Neo storage unencrypted))
  endif
  ifeq ($(shell grep -E '^[[:space:]]*ALLOW_UPDATES=0'$(NEO_STRUC_FILE) 2>/dev/null),)
  else
    $(warning WARNING:$(NEO_STRUC_FILE) has ALLOW_UPDATES=0 (isolated Neo updates require manual flashing))
  endif
endif
ifeq ($(USE_EXTERNAL_TRUST_ENGINE),1)
  CFLAGS += -D__USE_EXTERNAL_TRUST_ENGINE__
  NEO_FEATURES += external_trust_engine
endif
CFLAGS += -D__MAX_BOOTLOOPS__=$(MAX_BOOTLOOPS)
ifeq ($(PARTITION_LEVEL),permissive)
  CFLAGS += -D__PARTITION_PERMISSIVE__
  $(warning WARNING: PARTITION_LEVEL=permissive is insecure and only for testing)
else ifeq ($(PARTITION_LEVEL),normal)
  CFLAGS += -D__PARTITION_NORMAL__
else
  CFLAGS += -D__PARTITION_SECURE__
endif
ifeq ($(USE_STRICT_IPC),0)
  CFLAGS += -D__NO_STRICT_IPC__
endif
ifeq ($(USE_BOOT_PROTECT),0)
  CFLAGS += -D__NO_BOOT_PROTECT__
endif
ifneq ($(strip$(NEO_FEATURES)),)
  NEO_CARGO_FEATURES = --features "$(strip$(NEO_FEATURES))"
else
  NEO_CARGO_FEATURES =
endif

RUST_TARGET ?= $(DEF_RUST_TARGET)

OUT = $(CURDIR)/out
CONFIG_STAMP = $(OUT)/.config_$(CONFIG)
OUT_TESTS = $(OUT)/tests
TARGET = $(OUT)/kernel
TARGET_TESTS = $(OUT_TESTS)/run_tests
DIRS = assembly clock screen memory utils keyboard shell filesystem userspace updates drivers $(ANTARTICA_DIR) modules
DIRS_ALL = assembly clock screen memory utils keyboard shell filesystem userspace updates drivers antartica modules
OBJECTS = $(foreach dir,$(DIRS),$(OUT)/$(dir).o)
KERNEL_OBJECT = $(OUT)/kernel.o
TEST_FILES = $(wildcard tests/*.c)
TEST_OBJECTS = $(patsubst tests/%.c,$(OUT_TESTS)/\%.o,$(TEST
