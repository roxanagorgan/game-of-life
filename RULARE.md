# Ghid de rulare

## 1. Construieste imaginea

```bash
make clean                                              # sterge binarele (altfel containerul nu recompileaza)
docker build -t game-of-life-mpi .                      # construieste imaginea (Ubuntu + gcc + OpenMPI)
```

## 2. Rulare completa (serial + MPI + validare)

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi
```

## 3. Rulare cu parametri (variabile de mediu)

```bash
docker run --rm -v "$(pwd):/project" -e ROWS=1000 -e COLS=1000 -e STEPS=100 -e PROCS=4 -e PATTERN=random game-of-life-mpi
```

## 4. Interfata web in Docker

```bash
docker run --rm -p 8080:8080 -v "$(pwd):/project" game-of-life-mpi bash docker-ui.sh
```
