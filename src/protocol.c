#define _POSIX_C_SOURCE 200809L
#include "jobrunner.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#ifndef PIPE_BUF
#define PIPE_BUF 4096
#endif

_Static_assert(sizeof(ResultRecord) <= PIPE_BUF,
               "ResultRecord must fit in one atomic pipe write");
_Static_assert(sizeof(JobRecord) <= PIPE_BUF,
               "JobRecord must fit in one atomic pipe write");

int write_job_record(int fd, const JobRecord *record)
{
    /* One write keeps a fixed-size job record indivisible among pipe readers. */
    for (;;) {
        ssize_t written = write(fd, record, sizeof(*record));
        if (written == (ssize_t)sizeof(*record)) return 0;
        if (written < 0 && errno == EINTR) continue;
        if (written >= 0) errno = EIO;
        return -1;
    }
}

int write_result_record(int fd, const ResultRecord *record)
{
    /* One write per record: records <= PIPE_BUF cannot interleave. */
    for (;;) {
        ssize_t written = write(fd, record, sizeof(*record));
        if (written == (ssize_t)sizeof(*record)) return 0;
        if (written < 0 && errno == EINTR) continue;
        if (written >= 0) errno = EIO;
        return -1;
    }
}

/* Linux pipe writes are fixed-size and <= PIPE_BUF. A blocking read asking
 * for exactly one record consumes the available record as a unit in this
 * project protocol. A short read is treated as a protocol violation. */
static int read_one_job(int fd, JobRecord *record)
{
    for (;;) {
        ssize_t count = read(fd, record, sizeof(*record));
        if (count == 0) return 0;
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return -1;
        if (count != (ssize_t)sizeof(*record)) {
            errno = EPROTO;
            return -1;
        }
        return 1;
    }
}

int protocol_read_job_record(int fd, JobRecord *record)
{
    return read_one_job(fd, record);
}

int64_t monotonic_now_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    return (int64_t)ts.tv_sec * INT64_C(1000000000) + ts.tv_nsec;
}

const char *job_type_name(uint32_t type)
{
    switch (type) {
    case JOB_PRIME: return "PRIME";
    case JOB_SUM: return "SUM";
    case JOB_SLEEP: return "SLEEP";
    default: return "UNKNOWN";
    }
}
