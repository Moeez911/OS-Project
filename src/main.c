#define _POSIX_C_SOURCE 200809L
#include "jobrunner.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream,
        "Usage: %s -j JOBS_FILE -w WORKERS -o RESULTS_FILE\n"
        "       %s --help\n\n"
        "Options:\n"
        "  -j, --jobs FILE       Input job file (one job per line)\n"
        "  -w, --workers N      Worker processes, 1..8\n"
        "  -o, --output FILE    Results output file\n"
        "  -h, --help           Show this help\n\n"
        "Job formats:\n"
        "  ID PRIME N           Count primes in 1..N (N <= %lld)\n"
        "  ID SUM FILE          Sum whitespace-separated integers in FILE\n"
        "  ID SLEEP SECONDS     Sleep (0..%lld seconds)\n",
        program, program, (long long)MAX_PRIME_N, (long long)MAX_SLEEP_SECONDS);
}

int main(int argc, char **argv)
{
    ManagerOptions options = { .worker_count = 0, .jobs_path = NULL, .results_path = NULL };
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(stdout, argv[0]);
            return 0;
        }
        if ((strcmp(argv[i], "-j") == 0 || strcmp(argv[i], "--jobs") == 0) && i + 1 < argc) {
            options.jobs_path = argv[++i];
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) && i + 1 < argc) {
            options.results_path = argv[++i];
        } else if ((strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--workers") == 0) && i + 1 < argc) {
            errno = 0;
            char *end = NULL;
            unsigned long value = strtoul(argv[++i], &end, 10);
            if (errno != 0 || end == argv[i] || *end != '\0' || value < 1 || value > MAX_WORKERS) {
                fprintf(stderr, "Invalid worker count: %s (expected 1..%d)\n", argv[i], MAX_WORKERS);
                return 2;
            }
            options.worker_count = (size_t)value;
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            print_usage(stderr, argv[0]);
            return 2;
        }
    }

    if (options.jobs_path == NULL || options.results_path == NULL || options.worker_count == 0) {
        print_usage(stderr, argv[0]);
        return 2;
    }
    return manager_run(&options);
}
