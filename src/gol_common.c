#include "gol.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t splitmix64(uint64_t x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static int parse_int_arg(const char *text, int min_value, int *out)
{
    char *end = NULL;
    long value;

    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < min_value || value > INT_MAX) {
        return 0;
    }

    *out = (int)value;
    return 1;
}

void config_defaults(config_t *cfg)
{
    cfg->rows = 1000;
    cfg->cols = 1000;
    cfg->steps = 100;
    cfg->seed = 1;
    cfg->pattern = PATTERN_RANDOM;
    cfg->output_path = NULL;
    cfg->output_every = 0;
}

pattern_t parse_pattern(const char *text)
{
    if (strcmp(text, "glider") == 0) {
        return PATTERN_GLIDER;
    }
    if (strcmp(text, "oscillator") == 0 || strcmp(text, "blinker") == 0) {
        return PATTERN_OSCILLATOR;
    }
    return PATTERN_RANDOM;
}

const char *pattern_name(pattern_t pattern)
{
    switch (pattern) {
    case PATTERN_GLIDER:
        return "glider";
    case PATTERN_OSCILLATOR:
        return "oscillator";
    case PATTERN_RANDOM:
    default:
        return "random";
    }
}

int parse_common_args(int argc, char **argv, config_t *cfg, int *help)
{
    int i;

    *help = 0;
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            *help = 1;
            return 1;
        } else if (strcmp(argv[i], "--rows") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1, &cfg->rows)) {
                return 0;
            }
        } else if (strcmp(argv[i], "--cols") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1, &cfg->cols)) {
                return 0;
            }
        } else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, &cfg->steps)) {
                return 0;
            }
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            int seed;
            if (!parse_int_arg(argv[++i], 0, &seed)) {
                return 0;
            }
            cfg->seed = (unsigned int)seed;
        } else if (strcmp(argv[i], "--pattern") == 0 && i + 1 < argc) {
            cfg->pattern = parse_pattern(argv[++i]);
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            cfg->output_path = argv[++i];
        } else if (strcmp(argv[i], "--output-every") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, &cfg->output_every)) {
                return 0;
            }
        } else {
            return 0;
        }
    }
    return 1;
}

void print_usage(FILE *out, const char *program)
{
    fprintf(out,
            "Usage: %s [options]\n"
            "Options:\n"
            "  --rows N             number of grid rows, default 1000\n"
            "  --cols N             number of grid columns, default 1000\n"
            "  --steps N            number of generations, default 100\n"
            "  --seed N             random seed for deterministic input, default 1\n"
            "  --pattern NAME       random, glider, oscillator, default random\n"
            "  --output PATH        write final grid as binary PGM\n"
            "  --output-every N     write frame_NNNNN.pgm every N generations (serial and MPI)\n"
            "  --help               show this message\n",
            program);
}

cell_t *checked_calloc(size_t count, size_t size)
{
    cell_t *ptr = (cell_t *)calloc(count, size);
    if (ptr == NULL) {
        fprintf(stderr, "Allocation failed for %zu bytes\n", count * size);
        exit(EXIT_FAILURE);
    }
    return ptr;
}

cell_t initial_cell(pattern_t pattern, int row, int col, int rows, int cols, unsigned int seed)
{
    int center_r = rows / 2;
    int center_c = cols / 2;

    if (pattern == PATTERN_GLIDER) {
        static const int cells[5][2] = {
            {0, 1}, {1, 2}, {2, 0}, {2, 1}, {2, 2}
        };
        int i;
        for (i = 0; i < 5; ++i) {
            if (row == center_r + cells[i][0] && col == center_c + cells[i][1]) {
                return 1;
            }
        }
        return 0;
    }

    if (pattern == PATTERN_OSCILLATOR) {
        return (row == center_r && col >= center_c - 1 && col <= center_c + 1) ? 1 : 0;
    }

    return (splitmix64(((uint64_t)seed << 32) ^ ((uint64_t)row << 16) ^ (uint64_t)col) & 3ULL) == 0ULL;
}

void init_full_grid(cell_t *grid, int rows, int cols, pattern_t pattern, unsigned int seed)
{
    int r;
    int c;

    for (r = 0; r < rows; ++r) {
        for (c = 0; c < cols; ++c) {
            grid[IDX(r, c, cols)] = initial_cell(pattern, r, c, rows, cols, seed);
        }
    }
}

void init_local_rows(cell_t *grid, int local_rows, int cols, int global_row_start,
                     int global_rows, pattern_t pattern, unsigned int seed)
{
    int r;
    int c;

    for (r = 1; r <= local_rows; ++r) {
        int global_r = global_row_start + r - 1;
        for (c = 0; c < cols; ++c) {
            grid[IDX(r, c, cols)] = initial_cell(pattern, global_r, c, global_rows, cols, seed);
        }
    }
}

void step_serial(const cell_t *current, cell_t *next, int rows, int cols)
{
    int r;
    int c;

    for (r = 0; r < rows; ++r) {
        int up = (r == 0) ? rows - 1 : r - 1;
        int down = (r == rows - 1) ? 0 : r + 1;

        for (c = 0; c < cols; ++c) {
            int left = (c == 0) ? cols - 1 : c - 1;
            int right = (c == cols - 1) ? 0 : c + 1;
            int alive =
                current[IDX(up, left, cols)] + current[IDX(up, c, cols)] + current[IDX(up, right, cols)] +
                current[IDX(r, left, cols)] + current[IDX(r, right, cols)] +
                current[IDX(down, left, cols)] + current[IDX(down, c, cols)] + current[IDX(down, right, cols)];
            cell_t self = current[IDX(r, c, cols)];

            next[IDX(r, c, cols)] = (alive == 3 || (self && alive == 2)) ? 1 : 0;
        }
    }
}

void write_pgm(const char *path, const cell_t *grid, int rows, int cols)
{
    FILE *file = fopen(path, "wb");
    int r;
    int c;

    if (file == NULL) {
        fprintf(stderr, "Cannot open output file: %s\n", path);
        exit(EXIT_FAILURE);
    }

    fprintf(file, "P5\n%d %d\n255\n", cols, rows);
    for (r = 0; r < rows; ++r) {
        for (c = 0; c < cols; ++c) {
            unsigned char pixel = grid[IDX(r, c, cols)] ? 255 : 0;
            fwrite(&pixel, 1, 1, file);
        }
    }

    fclose(file);
}

int rows_for_rank(int rows, int size, int rank)
{
    int base = rows / size;
    int rem = rows % size;
    return base + (rank < rem ? 1 : 0);
}

int start_row_for_rank(int rows, int size, int rank)
{
    int base = rows / size;
    int rem = rows % size;
    return rank * base + (rank < rem ? rank : rem);
}
