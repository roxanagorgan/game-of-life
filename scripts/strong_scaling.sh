#!/usr/bin/env bash
set -euo pipefail

ROWS="${ROWS:-10000}"
COLS="${COLS:-10000}"
STEPS="${STEPS:-100}"
PROCS="${PROCS:-1 4 8 16 32}"
OUT="results/strong_scaling.csv"

mkdir -p results
echo "processes,rows,cols,steps,total_time,compute_time,comm_time" > "$OUT"

for p in $PROCS; do
    line=$(mpirun -np "$p" ./gol_mpi --rows "$ROWS" --cols "$COLS" --steps "$STEPS" --pattern random --seed 1)
    total=$(echo "$line" | sed -n 's/.*time=\([0-9.]*\).*/\1/p')
    compute=$(echo "$line" | sed -n 's/.*compute=\([0-9.]*\).*/\1/p')
    comm=$(echo "$line" | sed -n 's/.*comm=\([0-9.]*\).*/\1/p')
    echo "$p,$ROWS,$COLS,$STEPS,$total,$compute,$comm" | tee -a "$OUT"
done
