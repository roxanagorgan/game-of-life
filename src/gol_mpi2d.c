/* Conway's Game of Life - varianta paralela cu descompunere 2D pe blocuri
 * si topologie carteziana MPI (MPI_Cart_create, MPI_Cart_shift).
 *
 * Aceasta este varianta BONUS ceruta in tema. Fata de descompunerea 1D
 * (src/gol_mpi.c), aici grila globala este impartita atat pe linii cat si pe
 * coloane, intr-o grila de procese dims[0] x dims[1]. Fiecare proces detine un
 * bloc dreptunghiular si schimba halo cu pana la 4 vecini (sus, jos, stanga,
 * dreapta). Avantajul teoretic: volumul de comunicatie per proces scade ca
 * O(1/sqrt(p)) in loc de a ramane constant ca la 1D, deci scaleaza mai bine la p mare.
 *
 * Schimbul de halo se face in doua faze, ca sa fie corecte si colturile (vecinii
 * diagonali), de care are nevoie stencil-ul cu 8 vecini:
 *   1. se schimba coloanele (stanga/dreapta) -> se umplu coloanele halo;
 *   2. se schimba liniile (sus/jos) trimitand linia INTREAGA, inclusiv coloanele
 *      halo tocmai umplute -> astfel colturile ajung automat la vecinii diagonali.
 */

#include "gol.h"

#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>

/* Calculeaza generatia urmatoare pe blocul local (indici 1..sub_rows, 1..sub_cols),
   folosind halo-ul din jur. stride = sub_cols + 2 (latimea cu halo). */
static void compute_block(const cell_t *cur, cell_t *nxt, int sub_rows, int sub_cols, int stride)
{
    int r;
    int c;

    for (r = 1; r <= sub_rows; ++r) {
        for (c = 1; c <= sub_cols; ++c) {
            int alive =
                cur[IDX(r - 1, c - 1, stride)] + cur[IDX(r - 1, c, stride)] + cur[IDX(r - 1, c + 1, stride)] +
                cur[IDX(r, c - 1, stride)] + cur[IDX(r, c + 1, stride)] +
                cur[IDX(r + 1, c - 1, stride)] + cur[IDX(r + 1, c, stride)] + cur[IDX(r + 1, c + 1, stride)];
            cell_t self = cur[IDX(r, c, stride)];

            nxt[IDX(r, c, stride)] = (alive == 3 || (self && alive == 2)) ? 1 : 0;
        }
    }
}

/* Aduna blocurile locale la rank 0 si scrie grila globala ca PGM.
   rank 0 calculeaza singur, din coordonatele carteziene, blocul fiecarui proces,
   deci nu e nevoie sa trimitem metadate. */
static void gather_and_write(const char *path, const cell_t *local, int sub_rows, int sub_cols,
                             int stride, int rows, int cols, int rank, int size, MPI_Comm cart,
                             const int *dims)
{
    cell_t *packed;
    int r;
    int c;

    /* impacheteaza interiorul blocului (fara halo) intr-un buffer contiguu */
    packed = checked_calloc((size_t)sub_rows * (size_t)sub_cols, sizeof(cell_t));
    for (r = 0; r < sub_rows; ++r) {
        for (c = 0; c < sub_cols; ++c) {
            packed[r * sub_cols + c] = local[IDX(r + 1, c + 1, stride)];
        }
    }

    if (rank != 0) {
        MPI_Send(packed, sub_rows * sub_cols, MPI_UNSIGNED_CHAR, 0, 200, cart);
        free(packed);
        return;
    }

    /* rank 0: plaseaza propriul bloc, apoi primeste si plaseaza blocurile celorlalti */
    {
        cell_t *full = checked_calloc((size_t)rows * (size_t)cols, sizeof(cell_t));
        int src;

        for (src = 0; src < size; ++src) {
            int coords[2];
            int br;
            int bc;
            int srows;
            int scols;
            int rstart;
            int cstart;
            cell_t *buf;

            MPI_Cart_coords(cart, src, 2, coords);
            srows = rows_for_rank(rows, dims[0], coords[0]);
            scols = rows_for_rank(cols, dims[1], coords[1]);
            rstart = start_row_for_rank(rows, dims[0], coords[0]);
            cstart = start_row_for_rank(cols, dims[1], coords[1]);

            if (src == 0) {
                buf = packed;
            } else {
                buf = checked_calloc((size_t)srows * (size_t)scols, sizeof(cell_t));
                MPI_Recv(buf, srows * scols, MPI_UNSIGNED_CHAR, src, 200, cart, MPI_STATUS_IGNORE);
            }

            for (br = 0; br < srows; ++br) {
                for (bc = 0; bc < scols; ++bc) {
                    full[IDX(rstart + br, cstart + bc, cols)] = buf[br * scols + bc];
                }
            }

            if (src != 0) {
                free(buf);
            }
        }

        write_pgm(path, full, rows, cols);
        free(full);
        free(packed);
    }
}

static void write_frame(const cell_t *local, int sub_rows, int sub_cols, int stride,
                        int rows, int cols, int rank, int size, MPI_Comm cart, const int *dims,
                        int generation)
{
    char path[128];
    snprintf(path, sizeof(path), "frame_%05d.pgm", generation);
    gather_and_write(path, local, sub_rows, sub_cols, stride, rows, cols, rank, size, cart, dims);
}

int main(int argc, char **argv)
{
    config_t cfg;
    cell_t *current;
    cell_t *next;
    int help;
    int world_rank;
    int rank;
    int size;
    int dims[2] = {0, 0};
    int periods[2] = {1, 1};   /* periodic pe ambele axe -> grila toroidala */
    int coords[2];
    int up;
    int down;
    int left;
    int right;
    int sub_rows;
    int sub_cols;
    int row_start;
    int col_start;
    int stride;
    int step;
    int r;
    int c;
    double t0;
    double t1;
    double comm_time = 0.0;
    double compute_time = 0.0;
    double max_total;
    double max_comm;
    double max_compute;
    MPI_Comm cart;
    MPI_Datatype col_type;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &world_rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    config_defaults(&cfg);
    if (!parse_common_args(argc, argv, &cfg, &help)) {
        if (world_rank == 0) {
            print_usage(stderr, argv[0]);
        }
        MPI_Finalize();
        return EXIT_FAILURE;
    }
    if (help) {
        if (world_rank == 0) {
            print_usage(stdout, argv[0]);
        }
        MPI_Finalize();
        return EXIT_SUCCESS;
    }

    /* Alege automat o grila de procese cat mai patrata (ex. 12 -> 4x3). */
    MPI_Dims_create(size, 2, dims);

    if (cfg.rows < dims[0] || cfg.cols < dims[1]) {
        if (world_rank == 0) {
            fprintf(stderr, "Grid too small for the %dx%d process mesh.\n", dims[0], dims[1]);
        }
        MPI_Finalize();
        return EXIT_FAILURE;
    }

    /* Creeaza topologia carteziana 2D si afla vecinii prin MPI_Cart_shift. */
    MPI_Cart_create(MPI_COMM_WORLD, 2, dims, periods, 1, &cart);
    MPI_Comm_rank(cart, &rank);
    MPI_Cart_coords(cart, rank, 2, coords);
    MPI_Cart_shift(cart, 0, 1, &up, &down);     /* axa 0 = linii: vecini sus/jos */
    MPI_Cart_shift(cart, 1, 1, &left, &right);  /* axa 1 = coloane: vecini stanga/dreapta */

    /* Blocul local, distribuit echilibrat pe fiecare axa. */
    sub_rows = rows_for_rank(cfg.rows, dims[0], coords[0]);
    sub_cols = rows_for_rank(cfg.cols, dims[1], coords[1]);
    row_start = start_row_for_rank(cfg.rows, dims[0], coords[0]);
    col_start = start_row_for_rank(cfg.cols, dims[1], coords[1]);
    stride = sub_cols + 2;

    current = checked_calloc((size_t)(sub_rows + 2) * (size_t)stride, sizeof(cell_t));
    next = checked_calloc((size_t)(sub_rows + 2) * (size_t)stride, sizeof(cell_t));

    /* Initializare deterministica dupa pozitia globala -> identica cu versiunea seriala. */
    for (r = 1; r <= sub_rows; ++r) {
        for (c = 1; c <= sub_cols; ++c) {
            current[IDX(r, c, stride)] =
                initial_cell(cfg.pattern, row_start + r - 1, col_start + c - 1, cfg.rows, cfg.cols, cfg.seed);
        }
    }

    /* Tip derivat pentru o coloana (sub_rows elemente, cu pas = stride) -
       necesar fiindca o coloana nu este contigua in memorie. */
    MPI_Type_vector(sub_rows, 1, stride, MPI_UNSIGNED_CHAR, &col_type);
    MPI_Type_commit(&col_type);

    if (cfg.output_every > 0) {
        write_frame(current, sub_rows, sub_cols, stride, cfg.rows, cfg.cols, rank, size, cart, dims, 0);
    }

    MPI_Barrier(cart);
    t0 = MPI_Wtime();

    for (step = 0; step < cfg.steps; ++step) {
        double tc0 = MPI_Wtime();

        /* Faza 1: schimb de coloane (stanga/dreapta). */
        MPI_Sendrecv(&current[IDX(1, 1, stride)], 1, col_type, left, 300,
                     &current[IDX(1, sub_cols + 1, stride)], 1, col_type, right, 300,
                     cart, MPI_STATUS_IGNORE);
        MPI_Sendrecv(&current[IDX(1, sub_cols, stride)], 1, col_type, right, 301,
                     &current[IDX(1, 0, stride)], 1, col_type, left, 301,
                     cart, MPI_STATUS_IGNORE);

        /* Faza 2: schimb de linii (sus/jos), trimitand linia intreaga (cu halo-ul
           de coloana deja umplut) -> colturile ajung corect la vecinii diagonali. */
        MPI_Sendrecv(&current[IDX(1, 0, stride)], stride, MPI_UNSIGNED_CHAR, up, 302,
                     &current[IDX(sub_rows + 1, 0, stride)], stride, MPI_UNSIGNED_CHAR, down, 302,
                     cart, MPI_STATUS_IGNORE);
        MPI_Sendrecv(&current[IDX(sub_rows, 0, stride)], stride, MPI_UNSIGNED_CHAR, down, 303,
                     &current[IDX(0, 0, stride)], stride, MPI_UNSIGNED_CHAR, up, 303,
                     cart, MPI_STATUS_IGNORE);

        comm_time += MPI_Wtime() - tc0;

        {
            double tp0 = MPI_Wtime();
            compute_block(current, next, sub_rows, sub_cols, stride);
            compute_time += MPI_Wtime() - tp0;
        }

        {
            cell_t *tmp = current;
            current = next;
            next = tmp;
        }

        if (cfg.output_every > 0 && (step + 1) % cfg.output_every == 0) {
            write_frame(current, sub_rows, sub_cols, stride, cfg.rows, cfg.cols, rank, size, cart, dims, step + 1);
        }
    }

    MPI_Barrier(cart);
    t1 = MPI_Wtime();

    if (cfg.output_path != NULL) {
        gather_and_write(cfg.output_path, current, sub_rows, sub_cols, stride,
                         cfg.rows, cfg.cols, rank, size, cart, dims);
    }

    {
        double local_total = t1 - t0;
        MPI_Reduce(&local_total, &max_total, 1, MPI_DOUBLE, MPI_MAX, 0, cart);
        MPI_Reduce(&comm_time, &max_comm, 1, MPI_DOUBLE, MPI_MAX, 0, cart);
        MPI_Reduce(&compute_time, &max_compute, 1, MPI_DOUBLE, MPI_MAX, 0, cart);
    }

    if (rank == 0) {
        printf("mode=mpi2d rows=%d cols=%d steps=%d processes=%d grid=%dx%d pattern=%s seed=%u "
               "time=%.6f compute=%.6f comm=%.6f\n",
               cfg.rows, cfg.cols, cfg.steps, size, dims[0], dims[1],
               pattern_name(cfg.pattern), cfg.seed, max_total, max_compute, max_comm);
    }

    MPI_Type_free(&col_type);
    MPI_Comm_free(&cart);
    free(current);
    free(next);
    MPI_Finalize();
    return EXIT_SUCCESS;
}
