# Conway's Game of Life cu MPI si interfata web

Acest proiect implementeaza tema din `tema_1.pdf`: un simulator pentru Conway's Game of Life pe grile 2D mari, cu versiune seriala, versiune paralela distribuita cu MPI si o interfata web conectata la backend-ul MPI pentru vizualizare interactiva.

Partea principala pentru tema este codul C/MPI. Interfata web nu simuleaza in browser: ea **compileaza si ruleaza efectiv codul C/MPI** pe server (`make` + `mpirun ./gol_mpi`) si afiseaza cadrele calculate de procesele MPI.

## Ce este Conway's Game of Life

Game of Life este un automat celular pe o grila 2D. Fiecare celula este fie vie, fie moarta. La fiecare generatie, starea fiecarei celule se calculeaza pe baza celor 8 vecini:

- o celula vie cu mai putin de 2 vecini vii moare;
- o celula vie cu 2 sau 3 vecini vii supravietuieste;
- o celula vie cu mai mult de 3 vecini vii moare;
- o celula moarta cu exact 3 vecini vii devine vie.

In implementarea C/MPI, grila are margini periodice, adica se comporta ca un tor: marginea de sus comunica logic cu marginea de jos, iar marginea din stanga cu cea din dreapta.

## Ce contine proiectul

```text
.
+-- Dockerfile
+-- docker-run.sh
+-- docker-ui.sh
+-- Makefile
+-- README.md
+-- RULARE.md
+-- include/
|   +-- gol.h
+-- src/
|   +-- gol_common.c
|   +-- gol_serial.c
|   +-- gol_mpi.c
|   +-- gol_mpi2d.c
+-- scripts/
|   +-- validate.sh
|   +-- strong_scaling.sh
|   +-- weak_scaling.sh
|   +-- plot_results.py
+-- web/
|   +-- index.html
|   +-- server.py
+-- report/
|   +-- referat.md
+-- results/
```

Rolul fisierelor importante:

- `src/gol_serial.c` - simulatorul serial.
- `src/gol_mpi.c` - simulatorul paralel cu MPI, descompunere 1D pe linii (solutia principala).
- `src/gol_mpi2d.c` - simulatorul paralel cu descompunere 2D pe blocuri si topologie carteziana (`MPI_Cart_create`) - varianta bonus.
- `src/gol_common.c` - reguli comune, initializare, scriere PGM, argumente.
- `include/gol.h` - declaratii comune.
- `Makefile` - compilare pentru `gol_serial` si `gol_mpi`.
- `docker-run.sh` - ruleaza automat serial + MPI + validare.
- `docker-ui.sh` - compileaza si porneste backend-ul web (interfata MPI).
- `web/index.html` - interfata grafica (controale MPI, animatie cadre).
- `web/server.py` - backend care ruleaza `make` si `mpirun ./gol_mpi` la cerere.
- `scripts/validate.sh` - compara rezultatul serial cu rezultatul MPI.
- `scripts/strong_scaling.sh` - experiment strong scaling.
- `scripts/weak_scaling.sh` - experiment weak scaling.
- `scripts/plot_results.py` - genereaza grafice din CSV-uri.
- `report/referat.md` - referatul teoretic (cele 7 capitole, cu rezultate experimentale).
- `RULARE.md` - ghid cu toate comenzile de rulare manuala.

## Cum functioneaza implementarea MPI

Varianta MPI foloseste descompunere 1D pe linii. Grila globala este impartita in benzi orizontale, iar fiecare proces MPI primeste un numar de linii.

Fiecare proces aloca doua linii suplimentare:

- o linie halo de sus;
- o linie halo de jos.

La fiecare generatie:

1. fiecare proces trimite prima si ultima linie locala catre procesele vecine;
2. fiecare proces primeste liniile halo de la vecini;
3. comunicarea foloseste `MPI_Irecv` si `MPI_Isend`, deci este non-blocking;
4. in timp ce comunicarea este pornita, procesul calculeaza liniile interioare;
5. dupa `MPI_Waitall`, calculeaza liniile de frontiera;
6. se interschimba grila curenta cu grila urmatoare.

Aceasta respecta cerintele din tema: MPI, descompunere de domeniu, halo exchange, comunicatie non-blocking si masurare performanta cu `MPI_Wtime`.

## Rulare cu Docker

Cu Docker nu trebuie sa instalezi manual GCC, Make sau MPI; ele sunt instalate in container (Ubuntu 24.04). Functioneaza identic pe Mac, Linux si Windows. Exemplele de mai jos folosesc sintaxa de shell Unix (`$(pwd)` = folderul curent); pe Windows in PowerShell inlocuieste `$(pwd)` cu calea completa, de ex. `F:\Ioana - tema`.

### 1. Build imagine Docker

Din terminal, intra in folderul proiectului:

```bash
cd "/Users/ioanaroxanaporoch/Downloads/ioana - tema"
docker build -t game-of-life-mpi .
```

Imaginea Docker instaleaza:

- Ubuntu 24.04;
- GCC;
- Make;
- OpenMPI;
- Python 3;
- Matplotlib.

## Rulare completa cu o singura comanda

Aceasta comanda compileaza proiectul, ruleaza versiunea seriala, ruleaza versiunea MPI si verifica daca rezultatele sunt identice bit-cu-bit:

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi
```

La final trebuie sa vezi:

```text
Validation passed: serial and MPI outputs are bit-identical.
```

Asta inseamna ca implementarea MPI produce acelasi rezultat ca implementarea seriala pentru testul rulat.

Fisierele generate apar in:

```text
results/
```

Exemple de fisiere:

- `results/final_serial.pgm`
- `results/final_mpi.pgm`

## Rulare cu parametri

Poti controla dimensiunea grilei, numarul de generatii, numarul de procese MPI si pattern-ul:

```bash
docker run --rm -v "$(pwd):/project" -e ROWS=1000 -e COLS=1000 -e STEPS=100 -e PROCS=4 -e PATTERN=random game-of-life-mpi
```

Variabile disponibile:

```text
ROWS      numar de linii
COLS      numar de coloane
STEPS     numar de generatii
PROCS     numar de procese MPI
PATTERN   glider, oscillator sau random
SEED      seed pentru random
```

Exemplu mai mic si rapid:

```bash
docker run --rm -v "$(pwd):/project" -e ROWS=100 -e COLS=100 -e STEPS=50 -e PROCS=4 -e PATTERN=glider game-of-life-mpi
```

## Interfata web (conectata la backend-ul MPI)

Interfata web nu simuleaza in browser: ea compileaza si ruleaza efectiv codul C/MPI
pe server. Browserul trimite parametrii catre backend (`web/server.py`), care ruleaza
`mpirun -np N ./gol_mpi`, colecteaza cadrele scrise de procesele MPI (gather la rank 0)
si le trimite inapoi pentru animatie. Statisticile afisate (procese, timp) sunt cele
reale, raportate de MPI.

Pornire in Docker:

```bash
docker run --rm -p 8080:8080 -v "$(pwd):/project" game-of-life-mpi bash docker-ui.sh
```

Pornire nativa (Linux/Mac cu OpenMPI):

```bash
python3 web/server.py
```

Apoi deschide in browser:

```text
http://localhost:8080
```

Daca portul 8080 este ocupat, foloseste alt port (`-p 8081:8080` in Docker, sau
`PORT=8081 python3 web/server.py` nativ) si deschide `http://localhost:8081`.

### Ce face interfata

Flux de utilizare:

1. Alege **Varianta MPI**: `1D pe linii` (`gol_mpi`) sau `2D carteziana` (`gol_mpi2d`).
2. Regleaza din slidere: **Procese MPI**, **Dimensiune grila**, **Generatii**,
   **Seed aleator**, **Viteza (delay ms)**.
3. **⚙ Compileaza MPI** - serverul ruleaza `make`.
4. **▶ Porneste simularea** - serverul ruleaza `mpirun ./gol_mpi` (sau `./gol_mpi2d`);
   animatia porneste. La varianta 2D, statusul arata si grila de procese (ex. `2x2`).
5. **■ Opreste** - opreste animatia.

In sectiunea **Status live** vezi statistici reale de la MPI: generatia curenta,
celule vii, numarul de procese si timpul total.

Detalii complete de rulare manuala (toate comenzile) sunt in `RULARE.md`.

## Rulare manuala in Docker

Serial:

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi ./gol_serial --rows 100 --cols 100 --steps 50 --pattern glider --output results/final_serial.pgm
```

MPI cu 4 procese:

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi mpirun --allow-run-as-root -np 4 ./gol_mpi --rows 100 --cols 100 --steps 50 --pattern glider --output results/final_mpi.pgm
```

Validare:

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi bash scripts/validate.sh
```

## Compilare fara Docker

Pe Linux sau pe un cluster cu OpenMPI/MPICH:

```bash
make
```

Rulare seriala:

```bash
./gol_serial --rows 1000 --cols 1000 --steps 100 --pattern random --seed 1 --output results/final_serial.pgm
```

Rulare MPI:

```bash
mpirun -np 4 ./gol_mpi --rows 1000 --cols 1000 --steps 100 --pattern random --seed 1 --output results/final_mpi.pgm
```

## Experimente pentru referat

Strong scaling: grila ramane fixa, iar numarul de procese creste.

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi bash scripts/strong_scaling.sh
```

Weak scaling: dimensiunea problemei creste proportional cu numarul de procese.

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi bash scripts/weak_scaling.sh
```

Rezultatele sunt salvate in:

```text
results/strong_scaling.csv
results/weak_scaling.csv
```

Generare grafice:

```bash
docker run --rm -v "$(pwd):/project" game-of-life-mpi python3 scripts/plot_results.py
```

Graficele rezultate apar in `results/`:

- `strong_speedup.png`
- `strong_efficiency.png`
- `strong_compute_comm.png`
- `weak_time.png`

## Interpretarea rezultatelor

Output-ul serial arata similar cu:

```text
mode=serial rows=100 cols=100 steps=50 pattern=glider seed=1 time=0.000923
```

Output-ul MPI arata similar cu:

```text
mode=mpi rows=100 cols=100 steps=50 processes=4 pattern=glider seed=1 time=0.000314 compute=0.000215 comm=0.000091
```

Campuri importante:

- `time` - timpul total de executie;
- `compute` - timpul petrecut in calcul local;
- `comm` - timpul petrecut in comunicatii MPI;
- `processes` - numarul de procese MPI.

Pentru referat, aceste valori se folosesc pentru:

- timp total vs. numar procese;
- speedup;
- eficienta paralela;
- comparatie calcul vs. comunicatie.

## Observatii

Interfata web foloseste efectiv codul C/MPI: la apasarea butoanelor, serverul ruleaza `make` si `mpirun ./gol_mpi`, iar animatia afiseaza cadrele calculate de procesele MPI. Codul evaluabil pentru partea de algoritmi paraleli ramane implementarea C/MPI din `src/gol_mpi.c`.

Timpii afisati in interfata includ si scrierea cadrelor (gather la fiecare generatie). Pentru masuratori de performanta "curate" foloseste scripturile de scaling (`scripts/strong_scaling.sh`, `scripts/weak_scaling.sh`), care ruleaza fara `--output-every`.

Pentru grile foarte mari, de exemplu `10000 x 10000`, foloseste containerul sau un cluster. Pe laptop, aceste dimensiuni pot consuma mult timp si memorie.
