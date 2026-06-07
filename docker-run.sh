#!/usr/bin/env bash
set -euo pipefail

ROWS="${ROWS:-100}"
COLS="${COLS:-100}"
STEPS="${STEPS:-50}"
PROCS="${PROCS:-4}"
PATTERN="${PATTERN:-glider}"
SEED="${SEED:-1}"

make
mkdir -p results

echo "Running serial version..."
./gol_serial \
    --rows "$ROWS" \
    --cols "$COLS" \
    --steps "$STEPS" \
    --pattern "$PATTERN" \
    --seed "$SEED" \
    --output results/final_serial.pgm

echo "Running MPI version with $PROCS processes..."
mpirun --allow-run-as-root -np "$PROCS" ./gol_mpi \
    --rows "$ROWS" \
    --cols "$COLS" \
    --steps "$STEPS" \
    --pattern "$PATTERN" \
    --seed "$SEED" \
    --output results/final_mpi.pgm

echo "Comparing serial and MPI output..."
cmp results/final_serial.pgm results/final_mpi.pgm

echo "Done. Outputs:"
echo "  results/final_serial.pgm"
echo "  results/final_mpi.pgm"
echo "Validation passed: serial and MPI outputs are bit-identical."
