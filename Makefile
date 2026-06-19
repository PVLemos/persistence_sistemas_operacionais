CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -pedantic

.PHONY: all clean demo

all: vsfs raid1

vsfs: src/vsfs.c
	$(CC) $(CFLAGS) -o $@ src/vsfs.c

raid1: src/raid1.c
	$(CC) $(CFLAGS) -o $@ src/raid1.c

demo: all
	./vsfs format disco.img
	./vsfs write disco.img 0 "arquivo persistente no vsfs"
	./vsfs read disco.img 0
	./raid1 init disk0.bin disk1.bin raid_meta.bin raid.log
	./raid1 write disk0.bin disk1.bin raid_meta.bin raid.log 0 "bloco persistente em raid1"
	./raid1 verify disk0.bin disk1.bin raid_meta.bin raid.log 0

clean:
	rm -f vsfs raid1 vsfs.exe raid1.exe disco.img disk0.bin disk1.bin raid_meta.bin raid.log

