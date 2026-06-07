#include "gol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_seconds(void)
{
    return (double)clock() / (double)CLOCKS_PER_SEC;
}

static void write_frame(const cell_t *grid, int rows, int cols, int step)
{
    char path[128];
    snprintf(path, sizeof(path), "frame_%05d.pgm", step);
    write_pgm(path, grid, rows, cols);
}

int main(int argc, char **argv)
{
    config_t cfg;
    cell_t *current;
    cell_t *next;
    int help;
    int step;
    double t0;
    double t1;

    config_defaults(&cfg);
    if (!parse_common_args(argc, argv, &cfg, &help)) {
        print_usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }
    if (help) {
        print_usage(stdout, argv[0]);
        return EXIT_SUCCESS;
    }

    current = checked_calloc((size_t)cfg.rows * (size_t)cfg.cols, sizeof(cell_t));
    next = checked_calloc((size_t)cfg.rows * (size_t)cfg.cols, sizeof(cell_t));
    init_full_grid(current, cfg.rows, cfg.cols, cfg.pattern, cfg.seed);

    if (cfg.output_every > 0) {
        write_frame(current, cfg.rows, cfg.cols, 0);
    }

    t0 = now_seconds();
    for (step = 1; step <= cfg.steps; ++step) {
        cell_t *tmp;
        step_serial(current, next, cfg.rows, cfg.cols);
        tmp = current;
        current = next;
        next = tmp;

        if (cfg.output_every > 0 && step % cfg.output_every == 0) {
            write_frame(current, cfg.rows, cfg.cols, step);
        }
    }
    t1 = now_seconds();

    if (cfg.output_path != NULL) {
        write_pgm(cfg.output_path, current, cfg.rows, cfg.cols);
    }

    printf("mode=serial rows=%d cols=%d steps=%d pattern=%s seed=%u time=%.6f\n",
           cfg.rows, cfg.cols, cfg.steps, pattern_name(cfg.pattern), cfg.seed, t1 - t0);

    free(current);
    free(next);
    return EXIT_SUCCESS;
}
