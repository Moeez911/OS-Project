#define _POSIX_C_SOURCE 200809L
#include "jobrunner.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int worker_loop(int job_read_fd, int result_write_fd)
{
    for (;;) {
        JobRecord job;
        int state = protocol_read_job_record(job_read_fd, &job);
        if (state == 0) return 0;
        if (state < 0) return 2;

        const char *crash_job = getenv("JOBRUNNER_TEST_CRASH_JOB");
        if (crash_job != NULL && *crash_job != '\0') {
            char *end = NULL;
            errno = 0;
            unsigned long long target = strtoull(crash_job, &end, 10);
            if (errno == 0 && end != crash_job && *end == '\0' &&
                target == (unsigned long long)job.job_id) {
                _exit(86);
            }
        }

        ResultRecord result;
        memset(&result, 0, sizeof(result));
        if (execute_job(&job, &result) != 0) {
            result.job_id = job.job_id;
            result.type = job.type;
            result.worker_pid = (int32_t)getpid();
            result.status = errno != 0 ? errno : EIO;
            (void)snprintf(result.message, sizeof(result.message), "worker execution error");
        }

        if (write_result_record(result_write_fd, &result) != 0) return 3;
    }
}
