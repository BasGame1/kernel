ifeq ($(origin CC),default)
  CC := riscv64-unknown-elf-gcc
endif
AR ?= riscv64-unknown-elf-ar
CFLAGS ?= -Wall -Wextra -Werror -O2 -ffreestanding -nostdlib -fno-stack-protector
OUT ?= out

all: $(OUT)/liblyncex_c.a

$(OUT)/libc.o: libc.c libc.h
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c libc.c -o $@

$(OUT)/liblyncex_c.a: $(OUT)/libc.o
	$(AR) rcs $@ $<

clean:
	rm -rf $(OUT)

.PHONY: all clean
