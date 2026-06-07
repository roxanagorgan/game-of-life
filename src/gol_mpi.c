#include "gol.h"

#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>

static void compute_local_range(const cell_t *current, cell_t *next, int from_row, int to_row, int cols)
{
    int r;
    int c;

    for (r = from_row; r <= to_row; ++r) {
        for (c = 0; c < cols; ++c) {
            int left = (c == 0) ? cols - 1 : c - 1;
            int right = (c == cols - 1) ? 0 : c + 1;
            int alive =
                current[IDX(r - 1, left, cols)] + current[IDX(r - 1, c, cols)] + current[IDX(r - 1, right, cols)] +
                current[IDX(r, left, cols)] + current[IDX(r, right, cols)] +
                current[IDX(r + 1, left, cols)] + current[IDX(r + 1, c, cols)] + current[IDX(r + 1, right, cols)];
            cell_t self = current[IDX(r, c, cols)];

            next[IDX(r, c, cols)] = (alive == 3 || (self && alive == 2)) ? 1 : 0;
        }
    }
}

static void gather_and_write(const char *path, const cell_t *local_grid, int local_rows,
                             int rows, int cols, int rank, int size)
{
    cell_t *full = NULL;
    int *counts = NULL;
    int *displs = NULL;
    int i;

    if (rank == 0) {
        full = checked_calloc((size_t)rows * (size_t)cols, sizeof(cell_t));
        counts = (int *)calloc((size_t)size, sizeof(int));
        displs = (int *)calloc((size_t)size, sizeof(int));
        if (counts == NULL || displs == NULL) {
            fprintf(stderr, "Allocation failed for gather metadata\n");
            MPI_Abort(MPI_COMM_WORLD, EXIT_FAILURE);
        }

        for (i = 0; i < size; ++i) {
            counts[i] = rows_for_rank(rows, size, i) * cols;
            displs[i] = start_row_for_rank(rows, size, i) * cols;
        }
    }

    MPI_Gatherv((void *)&local_grid[IDX(1, 0, cols)], local_rows * cols, MPI_UNSIGNED_CHAR,
                full, counts, displs, MPI_UNSIGNED_CHAR, 0, MPI_COMM_WORLD);

    if (rank == 0) {
        write_pgm(path, full, rows, cols);
        free(full);
        free(counts);
        free(displs);
    }
}

static void write_frame(const cell_t *local_grid, int local_rows, int rows, int cols,
                        int rank, int size, int generation)
{
    char path[128];
    snprintf(path, sizeof(path), "frame_%05d.pgm", generation);
    gather_and_write(path, local_grid, local_rows, rows, cols, rank, size);
}

int main(int argc, char **argv)
{
    config_t cfg;
    cell_t *current;
    cell_t *next;
    int help;
    int rank;
    int size;
    int up;
    int down;
    int local_rows;
    int row_start;
    int step;
    double t0;
    double t1;
    double comm_time = 0.0;
    double compute_time = 0.0;
    double max_total;
    double max_comm;
    double max_compute;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    config_defaults(&cfg);
    if (!parse_common_args(argc, argv, &cfg, &help)) {
        if (rank == 0) {
            print_usage(stderr, argv[0]);
        }
        MPI_Finalize();
        return EXIT_FAILURE;
    }
    if (help) {
        if (rank == 0) {
            print_usage(stdout, argv[0]);
        }
        MPI_Finalize();
        return EXIT_SUCCESS;
    }
    if (cfg.rows < size) {
        if (rank == 0) {
            fprintf(stderr, "Number of rows must be at least the number of MPI processes.\n");
        }
        MPI_Finalize();
        return EXIT_FAILURE;
    }

    /* Descompunere 1D: fiecare proces primeste o banda de linii. */
    local_rows = rows_for_rank(cfg.rows, size, rank);
    row_start = start_row_for_rank(cfg.rows, size, rank);
    /* Vecinii pe verticala, in inel periodic (grila toroidala):
       primul proces are ca vecin de sus ultimul proces, si invers. */
    up = (rank == 0) ? size - 1 : rank - 1;
    down = (rank == size - 1) ? 0 : rank + 1;

    /* Alocam local_rows + 2 linii: 1 linie halo sus + datele locale + 1 linie halo jos.
       Layout: linia 0 = halo sus, liniile 1..local_rows = date locale,
       linia local_rows+1 = halo jos. Folosim doua buffere (current/next). */
    current = checked_calloc((size_t)(local_rows + 2) * (size_t)cfg.cols, sizeof(cell_t));
    next = checked_calloc((size_t)(local_rows + 2) * (size_t)cfg.cols, sizeof(cell_t));
    init_local_rows(current, local_rows, cfg.cols, row_start, cfg.rows, cfg.pattern, cfg.seed);

    if (cfg.output_every > 0) {
        write_frame(current, local_rows, cfg.rows, cfg.cols, rank, size, 0);
    }

    MPI_Barrier(MPI_COMM_WORLD);
    t0 = MPI_Wtime();

    for (step = 0; step < cfg.steps; ++step) {
        MPI_Request reqs[4];
        double tc0;
        double tc1;
        double tw0;
        double tw1;
        double tp0;
        double tp1;

        /* --- HALO EXCHANGE (schimb de margini cu vecinii), non-blocking ---
           Tag-urile 100/101 potrivesc fiecare Isend cu Irecv-ul corespunzator.
           Primesc liniile halo de la vecini... */
        tc0 = MPI_Wtime();
        MPI_Irecv(&current[IDX(0, 0, cfg.cols)], cfg.cols, MPI_UNSIGNED_CHAR, up, 100,
                  MPI_COMM_WORLD, &reqs[0]);                          /* halo sus  <- vecinul up */
        MPI_Irecv(&current[IDX(local_rows + 1, 0, cfg.cols)], cfg.cols, MPI_UNSIGNED_CHAR, down, 101,
                  MPI_COMM_WORLD, &reqs[1]);                          /* halo jos  <- vecinul down */
        /* ...si imi trimit propriile linii de margine vecinilor. */
        MPI_Isend(&current[IDX(1, 0, cfg.cols)], cfg.cols, MPI_UNSIGNED_CHAR, up, 101,
                  MPI_COMM_WORLD, &reqs[2]);                          /* prima mea linie -> vecinul up */
        MPI_Isend(&current[IDX(local_rows, 0, cfg.cols)], cfg.cols, MPI_UNSIGNED_CHAR, down, 100,
                  MPI_COMM_WORLD, &reqs[3]);                          /* ultima mea linie -> vecinul down */
        tc1 = MPI_Wtime();
        comm_time += tc1 - tc0;

        /* SUPRAPUNERE calcul-comunicatie: cat timp mesajele "zboara", calculez
           liniile interioare (2..local_rows-1), care NU au nevoie de halo. */
        if (local_rows > 2) {
            tp0 = MPI_Wtime();
            compute_local_range(current, next, 2, local_rows - 1, cfg.cols);
            tp1 = MPI_Wtime();
            compute_time += tp1 - tp0;
        }

        /* Astept finalizarea schimbului de halo inainte de a calcula frontierele. */
        tw0 = MPI_Wtime();
        MPI_Waitall(4, reqs, MPI_STATUSES_IGNORE);
        tw1 = MPI_Wtime();
        comm_time += tw1 - tw0;

        /* Acum am halo-ul: calculez liniile de frontiera (prima si ultima linie locala),
           singurele care depind de datele primite de la vecini. */
        tp0 = MPI_Wtime();
        compute_local_range(current, next, 1, 1, cfg.cols);                       /* frontiera de sus */
        if (local_rows > 1) {
            compute_local_range(current, next, local_rows, local_rows, cfg.cols); /* frontiera de jos */
        }
        tp1 = MPI_Wtime();
        compute_time += tp1 - tp0;

        /* Interschimb bufferele: "next" (generatia tocmai calculata) devine "current". */
        {
            cell_t *tmp = current;
            current = next;
            next = tmp;
        }

        if (cfg.output_every > 0 && (step + 1) % cfg.output_every == 0) {
            write_frame(current, local_rows, cfg.rows, cfg.cols, rank, size, step + 1);
        }
    }

    MPI_Barrier(MPI_COMM_WORLD);
    t1 = MPI_Wtime();

    if (cfg.output_path != NULL) {
        gather_and_write(cfg.output_path, current, local_rows, cfg.rows, cfg.cols, rank, size);
    }

    {
        double local_total = t1 - t0;
        MPI_Reduce(&local_total, &max_total, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
        MPI_Reduce(&comm_time, &max_comm, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
        MPI_Reduce(&compute_time, &max_compute, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    }

    if (rank == 0) {
        printf("mode=mpi rows=%d cols=%d steps=%d processes=%d pattern=%s seed=%u time=%.6f compute=%.6f comm=%.6f\n",
               cfg.rows, cfg.cols, cfg.steps, size, pattern_name(cfg.pattern), cfg.seed,
               max_total, max_compute, max_comm);
    }

    free(current);
    free(next);
    MPI_Finalize();
    return EXIT_SUCCESS;
}
