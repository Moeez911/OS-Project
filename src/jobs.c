#define _POSIX_C_SOURCE 200809L
#include "jobrunner.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int run_prime(int64_t n, int64_t *count)
{
    if (n < 0 || n > MAX_PRIME_N) {
        errno = ERANGE;
        return -1;
    }
    if (n < 2) {
        *count = 0;
        return 0;
    }

    size_t length = (size_t)n + 1U;
    unsigned char *composite = calloc(length, sizeof(*composite));
    if (composite == NULL) return -1;

    for (int64_t p = 2; p <= n / p; ++p) {
        if (composite[p] == 0) {
            for (int64_t multiple = p * p; multiple <= n; multiple += p) {
                composite[multiple] = 1;
            }
        }
    }

    int64_t total = 0;
    for (int64_t value = 2; value <= n; ++value) {
        if (composite[value] == 0) ++total;
    }
    free(composite);
    *count = total;
    return 0;
}

static int run_sum(const char *path, int64_t *sum)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) return -1;

    int64_t total = 0;
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    while ((length = getline(&line, &capacity, file)) >= 0) {
        (void)length;
        char *cursor = line;
        while (*cursor != '\0') {
            while (isspace((unsigned char)*cursor)) ++cursor;
            if (*cursor == '\0') break;

            errno = 0;
            char *end = NULL;
            intmax_t value = strtoimax(cursor, &end, 10);
            if (cursor == end || errno == ERANGE) {
                free(line);
                (void)fclose(file);
                errno = EINVAL;
                return -1;
            }
            if (*end != '\0' && !isspace((unsigned char)*end)) {
                free(line);
                (void)fclose(file);
                errno = EINVAL;
                return -1;
            }
            if ((value > 0 && total > INT64_MAX - value) ||
                (value < 0 && total < INT64_MIN - value)) {
                free(line);
                (void)fclose(file);
                errno = ERANGE;
                return -1;
            }
            total += (int64_t)value;
            cursor = end;
        }
    }

    int read_error = ferror(file);
    free(line);
    if (fclose(file) != 0 || read_error) {
        if (read_error) errno = EIO;
        return -1;
    }
    *sum = total;
    return 0;
}

static int run_sleep(int64_t seconds)
{
    if (seconds < 0 || seconds > MAX_SLEEP_SECONDS) {
        errno = ERANGE;
        return -1;
    }
    struct timespec remaining = { .tv_sec = (time_t)seconds, .tv_nsec = 0 };
    while (nanosleep(&remaining, &remaining) != 0) {
        if (errno != EINTR) return -1;
    }
    return 0;
}

int execute_job(const JobRecord *job, ResultRecord *result)
{
    int64_t start = monotonic_now_ns();
    if (start < 0) return -1;

    int status = 0;
    int64_t value = 0;
    errno = 0;
    switch (job->type) {
    case JOB_PRIME: status = run_prime(job->numeric_arg, &value); break;
    case JOB_SUM: status = run_sum(job->path, &value); break;
    case JOB_SLEEP:
        status = run_sleep(job->numeric_arg);
        value = job->numeric_arg;
        break;
    default:
        errno = EINVAL;
        status = -1;
        break;
    }

    int saved_errno = errno;
    int64_t finish = monotonic_now_ns();
    if (finish < 0) return -1;

    result->job_id = job->job_id;
    result->type = job->type;
    result->worker_pid = (int32_t)getpid();
    result->status = status == 0 ? 0 : (saved_errno != 0 ? saved_errno : EIO);
    result->value = value;
    result->elapsed_ns = (uint64_t)(finish - start);
    if (status == 0) {
        (void)snprintf(result->message, sizeof(result->message), "OK");
    } else {
        (void)snprintf(result->message, sizeof(result->message), "%s", strerror(result->status));
    }
    return 0;
}
