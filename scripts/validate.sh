#!/usr/bin/env bash
set -euo pipefail

ROWS="${ROWS:-64}"
COLS="${COLS:-64}"
STEPS="${STEPS:-100}"
PROCS="${PROCS:-4}"
SEED="${SEED:-7}"

./gol_serial --rows "$ROWS" --cols "$COLS" --steps "$STEPS" --seed "$SEED" --pattern random --output results/final_serial.pgm
mpirun -np "$PROCS" ./gol_mpi --rows "$ROWS" --cols "$COLS" --steps "$STEPS" --seed "$SEED" --pattern random --output results/final_mpi.pgm

cmp results/final_serial.pgm results/final_mpi.pgm
echo "Validation passed: serial and MPI outputs are bit-identical."
