#ifndef JOBRUNNER_H
#define JOBRUNNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define JOB_PATH_CAP 48
#define RESULT_MESSAGE_CAP 80
#define MAX_WORKERS 8
#define MAX_JOBS 100000
#define MAX_PRIME_N 10000000LL
#define MAX_SLEEP_SECONDS 3600LL

typedef enum {
    JOB_PRIME = 1,
    JOB_SUM = 2,
    JOB_SLEEP = 3
} JobType;

typedef struct {
    uint32_t job_id;
    uint32_t type;
    int64_t numeric_arg;
    char path[JOB_PATH_CAP];
} JobRecord;

typedef struct {
    uint32_t job_id;
    int32_t worker_pid;
    uint32_t type;
    int32_t status;
    int64_t value;
    uint64_t elapsed_ns;
    char message[RESULT_MESSAGE_CAP];
} ResultRecord;

typedef struct {
    uint32_t id;
    JobType type;
    int64_t numeric_arg;
    char path[JOB_PATH_CAP];
    size_t source_line;
    bool dispatched;
    bool received;
} Job;

typedef struct {
    pid_t pid;
    bool alive;
    size_t jobs_completed;
    int wait_status;
} WorkerInfo;

typedef struct {
    size_t worker_count;
    const char *jobs_path;
    const char *results_path;
} ManagerOptions;

_Static_assert(sizeof(JobRecord) <= 64, "JobRecord must not exceed 64 bytes");

int manager_run(const ManagerOptions *options);
int worker_loop(int job_read_fd, int result_write_fd);
int execute_job(const JobRecord *job, ResultRecord *result);
int protocol_read_job_record(int fd, JobRecord *record);
int write_job_record(int fd, const JobRecord *record);
int write_result_record(int fd, const ResultRecord *record);
int64_t monotonic_now_ns(void);
const char *job_type_name(uint32_t type);

#endif
