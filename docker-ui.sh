#!/usr/bin/env bash
set -euo pipefail

# Asigura binarul MPI (backend-ul web ruleaza efectiv ./gol_mpi prin mpirun).
make

echo "Open in browser: http://localhost:8080"
exec python3 web/server.py
