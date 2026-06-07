#ifndef GOL_H
#define GOL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef unsigned char cell_t;

typedef enum {
    PATTERN_RANDOM = 0,
    PATTERN_GLIDER,
    PATTERN_OSCILLATOR
} pattern_t;

typedef struct {
    int rows;
    int cols;
    int steps;
    unsigned int seed;
    pattern_t pattern;
    const char *output_path;
    int output_every;
} config_t;

void config_defaults(config_t *cfg);
int parse_common_args(int argc, char **argv, config_t *cfg, int *help);
void print_usage(FILE *out, const char *program);

cell_t *checked_calloc(size_t count, size_t size);
pattern_t parse_pattern(const char *text);
const char *pattern_name(pattern_t pattern);

cell_t initial_cell(pattern_t pattern, int row, int col, int rows, int cols, unsigned int seed);
void init_full_grid(cell_t *grid, int rows, int cols, pattern_t pattern, unsigned int seed);
void init_local_rows(cell_t *grid, int local_rows, int cols, int global_row_start,
                     int global_rows, pattern_t pattern, unsigned int seed);

void step_serial(const cell_t *current, cell_t *next, int rows, int cols);
void write_pgm(const char *path, const cell_t *grid, int rows, int cols);

int rows_for_rank(int rows, int size, int rank);
int start_row_for_rank(int rows, int size, int rank);

#define IDX(row, col, cols) ((size_t)(row) * (size_t)(cols) + (size_t)(col))

#endif
