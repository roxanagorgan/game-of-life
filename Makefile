CC ?= gcc
MPICC ?= mpicc
CFLAGS ?= -O3 -std=c99 -Wall -Wextra -pedantic
CPPFLAGS ?= -Iinclude

COMMON = src/gol_common.c

.PHONY: all clean serial mpi mpi2d

all: serial mpi mpi2d

serial: gol_serial

mpi: gol_mpi

mpi2d: gol_mpi2d

gol_serial: $(COMMON) src/gol_serial.c include/gol.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(COMMON) src/gol_serial.c -o $@

gol_mpi: $(COMMON) src/gol_mpi.c include/gol.h
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $(COMMON) src/gol_mpi.c -o $@

gol_mpi2d: $(COMMON) src/gol_mpi2d.c include/gol.h
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $(COMMON) src/gol_mpi2d.c -o $@

clean:
	rm -f gol_serial gol_mpi gol_mpi2d *.o frame_*.pgm final_*.pgm
