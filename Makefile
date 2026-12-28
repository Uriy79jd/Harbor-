# Trying the kernel from a terminal: on a Mac with Apple's processor, or on Linux (also another processor, through qemu-aarch64).
#   make run SYSTEM=...   builds out/run; see test/run.c
OUT := out
SRC := $(wildcard kernel/*.c) $(wildcard kernel/*.S) test/run.c
ifeq ($(shell uname),Darwin)
CC := clang
FLAGS := -arch arm64 -framework IOSurface -framework CoreFoundation
else
CC := $(if $(filter aarch64,$(shell uname -m)),gcc,aarch64-linux-gnu-gcc)
FLAGS := -D_GNU_SOURCE -static -pthread
endif
$(OUT)/run: $(SRC) $(wildcard kernel/*.h) Makefile
	mkdir -p $(OUT)
	$(CC) $(FLAGS) -std=gnu11 -fno-strict-aliasing -O2 -g -Wall -Wno-unused-value -Wno-format-truncation $(SRC) -o $@
