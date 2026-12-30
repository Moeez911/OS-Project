#define _POSIX_C_SOURCE 200809L
#include "jobrunner.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t manager_interrupted = 0;

typedef struct {
    WorkerInfo *items;
    size_t count;
    size_t capacity;
} WorkerTable;

static void manager_signal_handler(int signo)
{
    (void)signo;
    manager_interrupted = 1;
}

static int install_signal_handlers(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = manager_signal_handler;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0 ||
        sigaction(SIGTERM, &action, NULL) != 0) {
        return -1;
    }

    struct sigaction ignore;
    memset(&ignore, 0, sizeof(ignore));
    ignore.sa_handler = SIG_IGN;
    sigemptyset(&ignore.sa_mask);
    return sigaction(SIGPIPE, &ignore, NULL);
}

static char *trim_left(char *text)
{
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') ++text;
    return text;
}

static int parse_positive_id(const char *text, uint32_t *out)
{
    if (text == NULL || *text == '\0') return -1;
    errno = 0;
    char *end = NULL;
    unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value == 0 || value > UINT32_MAX) return -1;
    *out = (uint32_t)value;
    return 0;
}

static int parse_nonnegative(const char *text, int64_t maximum, int64_t *out)
{
    if (text == NULL || *text == '\0') return -1;
    errno = 0;
    char *end = NULL;
    long long value = strtoll(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 0 || value > maximum) return -1;
    *out = (int64_t)value;
    return 0;
}

static int load_jobs(const char *path, Job **jobs_out, size_t *count_out)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        perror(path);
        return -1;
    }

    Job *jobs = NULL;
    size_t count = 0, capacity = 0, line_number = 0;
    char *line = NULL;
    size_t line_capacity = 0;
    int result = -1;

    while (getline(&line, &line_capacity, file) >= 0) {
        ++line_number;
        char *cursor = trim_left(line);
        if (*cursor == '\0' || *cursor == '\n' || *cursor == '#') continue;

        char *save = NULL;
        char *id_text = strtok_r(cursor, " \t\r\n", &save);
        char *type_text = strtok_r(NULL, " \t\r\n", &save);
        char *arg_text = strtok_r(NULL, " \t\r\n", &save);
        char *extra = strtok_r(NULL, " \t\r\n", &save);
        uint32_t id;
        if (id_text == NULL || type_text == NULL || arg_text == NULL || extra != NULL ||
            parse_positive_id(id_text, &id) != 0) {
            fprintf(stderr, "%s:%zu: invalid syntax; expected ID PRIME|SUM|SLEEP ARG\n", path, line_number);
            goto cleanup;
        }

        for (size_t i = 0; i < count; ++i) {
            if (jobs[i].id == id) {
                fprintf(stderr, "%s:%zu: duplicate job ID %" PRIu32 "\n", path, line_number, id);
                goto cleanup;
            }
        }

        Job job;
        memset(&job, 0, sizeof(job));
        job.id = id;
        job.source_line = line_number;
        if (strcmp(type_text, "PRIME") == 0) {
            job.type = JOB_PRIME;
            if (parse_nonnegative(arg_text, MAX_PRIME_N, &job.numeric_arg) != 0) {
                fprintf(stderr, "%s:%zu: PRIME argument must be 0..%" PRId64 "\n", path, line_number, (int64_t)MAX_PRIME_N);
                goto cleanup;
            }
        } else if (strcmp(type_text, "SLEEP") == 0) {
            job.type = JOB_SLEEP;
            if (parse_nonnegative(arg_text, MAX_SLEEP_SECONDS, &job.numeric_arg) != 0) {
                fprintf(stderr, "%s:%zu: SLEEP argument must be 0..%" PRId64 " seconds\n", path, line_number, (int64_t)MAX_SLEEP_SECONDS);
                goto cleanup;
            }
        } else if (strcmp(type_text, "SUM") == 0) {
            job.type = JOB_SUM;
            size_t length = strlen(arg_text);
            if (length == 0 || length >= sizeof(job.path)) {
                fprintf(stderr, "%s:%zu: SUM path must contain 1..%zu characters\n", path, line_number, sizeof(job.path) - 1);
                goto cleanup;
            }
            memcpy(job.path, arg_text, length + 1);
        } else {
            fprintf(stderr, "%s:%zu: unknown job type '%s'\n", path, line_number, type_text);
            goto cleanup;
        }

        if (count >= MAX_JOBS) {
            fprintf(stderr, "%s: job limit (%u) exceeded\n", path, MAX_JOBS);
            goto cleanup;
        }
        if (count == capacity) {
            size_t next_capacity = capacity == 0 ? 16 : capacity * 2;
            Job *resized = realloc(jobs, next_capacity * sizeof(*jobs));
            if (resized == NULL) {
                perror("realloc jobs");
                goto cleanup;
            }
            jobs = resized;
            capacity = next_capacity;
        }
        jobs[count++] = job;
    }

    if (ferror(file)) {
        perror("read jobs file");
        goto cleanup;
    }
    *jobs_out = jobs;
    *count_out = count;
    jobs = NULL;
    result = 0;

cleanup:
    free(jobs);
    free(line);
    (void)fclose(file);
    return result;
}

static int worker_table_add(WorkerTable *table, pid_t pid)
{
    if (table->count == table->capacity) {
        size_t next_capacity = table->capacity == 0 ? 16 : table->capacity * 2;
        WorkerInfo *resized = realloc(table->items, next_capacity * sizeof(*table->items));
        if (resized == NULL) return -1;
        table->items = resized;
        table->capacity = next_capacity;
    }
    table->items[table->count++] = (WorkerInfo){
        .pid = pid, .alive = true, .jobs_completed = 0, .wait_status = 0
    };
    return 0;
}

static int spawn_worker(int job_read_fd, int job_write_fd,
                        int result_read_fd, int result_write_fd,
                        WorkerTable *workers)
{
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }
    if (pid == 0) {
        struct sigaction default_action;
        memset(&default_action, 0, sizeof(default_action));
        default_action.sa_handler = SIG_DFL;
        sigemptyset(&default_action.sa_mask);
        (void)sigaction(SIGINT, &default_action, NULL);
        (void)sigaction(SIGTERM, &default_action, NULL);
        (void)close(job_write_fd);
        (void)close(result_read_fd);
        int exit_code = worker_loop(job_read_fd, result_write_fd);
        (void)close(job_read_fd);
        (void)close(result_write_fd);
        _exit(exit_code);
    }

    if (worker_table_add(workers, pid) != 0) {
        perror("allocate worker table");
        (void)kill(pid, SIGTERM);
        (void)waitpid(pid, NULL, 0);
        return -1;
    }
    printf("[Manager] Started worker PID %ld\n", (long)pid);
    fflush(stdout);
    return 0;
}

static WorkerInfo *find_worker(WorkerTable *workers, pid_t pid)
{
    for (size_t i = 0; i < workers->count; ++i) {
        if (workers->items[i].pid == pid) return &workers->items[i];
    }
    return NULL;
}

static size_t live_worker_count(const WorkerTable *workers)
{
    size_t live = 0;
    for (size_t i = 0; i < workers->count; ++i) if (workers->items[i].alive) ++live;
    return live;
}

static size_t outstanding_count(const Job *jobs, size_t job_count)
{
    size_t outstanding = 0;
    for (size_t i = 0; i < job_count; ++i) {
        if (jobs[i].dispatched && !jobs[i].received) ++outstanding;
    }
    return outstanding;
}

static int dispatch_one(Job *jobs, size_t job_count, size_t *next_job, int job_write_fd)
{
    if (*next_job >= job_count) return 0;
    if (job_write_fd < 0) {
        errno = EPIPE;
        return -1;
    }

    Job *job = &jobs[*next_job];
    JobRecord record;
    memset(&record, 0, sizeof(record));
    record.job_id = job->id;
    record.type = (uint32_t)job->type;
    record.numeric_arg = job->numeric_arg;
    memcpy(record.path, job->path, sizeof(record.path));
    if (write_job_record(job_write_fd, &record) != 0) {
        perror("write job pipe");
        return -1;
    }

    job->dispatched = true;
    ++(*next_job);
    printf("[Manager] Dispatched job %" PRIu32 " (%s)\n", job->id, job_type_name(record.type));
    fflush(stdout);
    return 1;
}

static int maybe_close_job_writer(int *job_write_fd, int *job_pipe_write_fd, size_t next_job, size_t job_count)
{
    if (*job_write_fd >= 0 && next_job >= job_count) {
        (void)close(*job_write_fd);
        *job_write_fd = -1;
        *job_pipe_write_fd = -1;
        printf("[Manager] All jobs dispatched; closed job-pipe write end.\n");
        fflush(stdout);
    }
    return 0;
}

static int write_result_line(FILE *results, const ResultRecord *record)
{
    double elapsed_ms = (double)record->elapsed_ns / 1000000.0;
    if (fprintf(results,
        "job_id=%" PRIu32 " worker_pid=%" PRId32 " type=%s status=%s result=%" PRId64
        " elapsed_ms=%.3f message=%s\n",
        record->job_id, record->worker_pid, job_type_name(record->type),
        record->status == 0 ? "OK" : "ERROR", record->value, elapsed_ms,
        record->message[0] != '\0' ? record->message : "(none)") < 0) {
        return -1;
    }
    return fflush(results);
}

static int consume_result_record(const ResultRecord *record, Job *jobs, size_t job_count,
                                 WorkerTable *workers, FILE *results)
{
    Job *matched = NULL;
    for (size_t i = 0; i < job_count; ++i) {
        if (jobs[i].id == record->job_id) {
            matched = &jobs[i];
            break;
        }
    }
    if (matched == NULL || !matched->dispatched || matched->received ||
        record->worker_pid <= 0 || record->type != (uint32_t)matched->type) {
        fprintf(stderr, "[Manager] Protocol error: unexpected result for job %" PRIu32 "\n", record->job_id);
        errno = EPROTO;
        return -1;
    }

    matched->received = true;
    WorkerInfo *worker = find_worker(workers, (pid_t)record->worker_pid);
    if (worker != NULL) ++worker->jobs_completed;
    if (write_result_line(results, record) != 0) {
        perror("write results file");
        return -1;
    }
    printf("[Manager] Received job %" PRIu32 " from PID %" PRId32 " (%s)\n",
           record->job_id, record->worker_pid, record->status == 0 ? "OK" : "ERROR");
    fflush(stdout);
    return 0;
}

static int consume_result_bytes(const unsigned char *bytes, size_t length,
                                unsigned char *buffer, size_t *used,
                                Job *jobs, size_t job_count, WorkerTable *workers,
                                FILE *results, size_t *records_consumed)
{
    if (*used + length > 8192U) {
        errno = EOVERFLOW;
        return -1;
    }
    memcpy(buffer + *used, bytes, length);
    *used += length;
    while (*used >= sizeof(ResultRecord)) {
        ResultRecord record;
        memcpy(&record, buffer, sizeof(record));
        memmove(buffer, buffer + sizeof(record), *used - sizeof(record));
        *used -= sizeof(record);
        if (consume_result_record(&record, jobs, job_count, workers, results) != 0) return -1;
        ++*records_consumed;
    }
    return 0;
}

static int drain_available_results(int fd, unsigned char *buffer, size_t *used,
                                   Job *jobs, size_t job_count, WorkerTable *workers,
                                   FILE *results, size_t *records_consumed)
{
    unsigned char temp[4096];
    for (;;) {
        ssize_t count = read(fd, temp, sizeof(temp));
        if (count > 0) {
            if (consume_result_bytes(temp, (size_t)count, buffer, used,
                                     jobs, job_count, workers, results,
                                     records_consumed) != 0) return -1;
            continue;
        }
        if (count == 0) return 0;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -1;
    }
}

static int reap_and_recover(WorkerTable *workers, int job_read_fd, int job_write_fd,
                            int result_read_fd, int result_write_fd,
                            size_t desired_workers, Job *jobs, size_t job_count,
                            size_t *next_job, size_t *new_dispatch_credit)
{
    for (;;) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WNOHANG);
        if (pid == 0) return 0;
        if (pid < 0) {
            if (errno == EINTR) continue;
            if (errno == ECHILD) return 0;
            perror("waitpid");
            return -1;
        }

        WorkerInfo *worker = find_worker(workers, pid);
        if (worker == NULL) {
            fprintf(stderr, "[Manager] Reaped unknown child PID %ld\n", (long)pid);
            continue;
        }
        worker->alive = false;
        worker->wait_status = status;
        if (WIFEXITED(status)) {
            printf("[Manager] Worker PID %ld exited with status %d (jobs=%zu)\n",
                   (long)pid, WEXITSTATUS(status), worker->jobs_completed);
        } else if (WIFSIGNALED(status)) {
            printf("[Manager] Worker PID %ld terminated by signal %d (jobs=%zu)\n",
                   (long)pid, WTERMSIG(status), worker->jobs_completed);
        }
        fflush(stdout);

        bool abnormal = !WIFEXITED(status) || WEXITSTATUS(status) != 0;
        size_t live = live_worker_count(workers);
        bool work_may_remain = (*next_job < job_count) || outstanding_count(jobs, job_count) > 0;
        if (!manager_interrupted && abnormal && work_may_remain && live < desired_workers) {
            printf("[Manager] Worker failure detected; starting a replacement.\n");
            fflush(stdout);
            if (spawn_worker(job_read_fd, job_write_fd, result_read_fd, result_write_fd, workers) != 0) {
                return -1;
            }
            if (*next_job < job_count) ++*new_dispatch_credit;
        }
    }
}

static void terminate_live_workers(WorkerTable *workers, int signal_number)
{
    for (size_t i = 0; i < workers->count; ++i) {
        if (workers->items[i].alive) (void)kill(workers->items[i].pid, signal_number);
    }
}

static int drain_after_workers_exit(int result_read_fd, unsigned char *buffer, size_t *used,
                                    Job *jobs, size_t job_count, WorkerTable *workers,
                                    FILE *results)
{
    unsigned char temp[4096];
    for (;;) {
        ssize_t count = read(result_read_fd, temp, sizeof(temp));
        if (count > 0) {
            size_t consumed = 0;
            if (consume_result_bytes(temp, (size_t)count, buffer, used,
                                     jobs, job_count, workers, results, &consumed) != 0) return -1;
            continue;
        }
        if (count == 0) break;
        if (errno == EINTR) continue;
        perror("read final result pipe");
        return -1;
    }
    if (*used != 0) {
        fprintf(stderr, "[Manager] Incomplete result record at end of stream.\n");
        errno = EPROTO;
        return -1;
    }
    return 0;
}

int manager_run(const ManagerOptions *options)
{
    int job_pipe[2] = {-1, -1};
    int result_pipe[2] = {-1, -1};
    int job_write_fd = -1;
    int result_flags;
    Job *jobs = NULL;
    size_t job_count = 0, next_job = 0;
    WorkerTable workers = {0};
    FILE *results = NULL;
    unsigned char result_buffer[8192U];
    size_t result_buffer_used = 0;
    int return_code = 1;
    bool interrupted_cleanup = false;

    manager_interrupted = 0;
    if (install_signal_handlers() != 0) {
        perror("install signal handlers");
        goto cleanup;
    }
    if (load_jobs(options->jobs_path, &jobs, &job_count) != 0) goto cleanup;
    results = fopen(options->results_path, "w");
    if (results == NULL) {
        perror(options->results_path);
        goto cleanup;
    }
    if (pipe(job_pipe) != 0) {
        perror("pipe job");
        goto cleanup;
    }
    if (pipe(result_pipe) != 0) {
        perror("pipe result");
        goto cleanup;
    }
    result_flags = fcntl(result_pipe[0], F_GETFL, 0);
    if (result_flags < 0 || fcntl(result_pipe[0], F_SETFL, result_flags | O_NONBLOCK) != 0) {
        perror("set result pipe nonblocking");
        goto cleanup;
    }

    printf("[Manager] Loaded %zu jobs. Starting %zu workers.\n", job_count, options->worker_count);
    for (size_t i = 0; i < options->worker_count; ++i) {
        if (spawn_worker(job_pipe[0], job_pipe[1], result_pipe[0], result_pipe[1], &workers) != 0) goto cleanup;
    }

    job_write_fd = job_pipe[1];
    size_t initial = job_count < options->worker_count ? job_count : options->worker_count;
    for (size_t i = 0; i < initial; ++i) {
        if (dispatch_one(jobs, job_count, &next_job, job_write_fd) < 0) goto cleanup;
    }
    maybe_close_job_writer(&job_write_fd, &job_pipe[1], next_job, job_count);

    while (live_worker_count(&workers) > 0) {
        if (manager_interrupted && !interrupted_cleanup) {
            interrupted_cleanup = true;
            printf("[Manager] Interrupt received; stopping dispatch and terminating workers.\n");
            fflush(stdout);
            if (job_write_fd >= 0) {
                (void)close(job_write_fd);
                job_write_fd = -1;
                job_pipe[1] = -1;
            }
            terminate_live_workers(&workers, SIGTERM);
        }

        struct pollfd descriptor = { .fd = result_pipe[0], .events = POLLIN | POLLHUP, .revents = 0 };
        int poll_status = poll(&descriptor, 1, 100);
        if (poll_status < 0 && errno != EINTR) {
            perror("poll result pipe");
            goto cleanup;
        }

        size_t received_now = 0;
        if (poll_status > 0 && (descriptor.revents & (POLLIN | POLLHUP))) {
            if (drain_available_results(result_pipe[0], result_buffer, &result_buffer_used,
                                        jobs, job_count, &workers, results,
                                        &received_now) != 0) {
                perror("read result pipe");
                goto cleanup;
            }
        }

        size_t recovery_dispatch_credit = 0;
        if (reap_and_recover(&workers, job_pipe[0], job_write_fd,
                             result_pipe[0], result_pipe[1], options->worker_count,
                             jobs, job_count, &next_job, &recovery_dispatch_credit) != 0) {
            goto cleanup;
        }

        if (!manager_interrupted) {
            size_t credit = received_now + recovery_dispatch_credit;
            while (credit > 0 && next_job < job_count) {
                if (dispatch_one(jobs, job_count, &next_job, job_write_fd) < 0) goto cleanup;
                --credit;
            }
            maybe_close_job_writer(&job_write_fd, &job_pipe[1], next_job, job_count);
        }
    }

    if (job_write_fd >= 0) {
        (void)close(job_write_fd);
        job_write_fd = -1;
        job_pipe[1] = -1;
    }
    if (job_pipe[0] >= 0) {
        (void)close(job_pipe[0]);
        job_pipe[0] = -1;
    }
    if (result_pipe[1] >= 0) {
        (void)close(result_pipe[1]);
        result_pipe[1] = -1;
    }
    if (drain_after_workers_exit(result_pipe[0], result_buffer, &result_buffer_used,
                                  jobs, job_count, &workers, results) != 0) goto cleanup;

    printf("\n[Manager] Final worker summary:\n");
    for (size_t i = 0; i < workers.count; ++i) {
        printf("  PID %-7ld jobs=%zu %s\n", (long)workers.items[i].pid,
               workers.items[i].jobs_completed, workers.items[i].alive ? "ALIVE" : "EXITED");
    }

    size_t missing = 0;
    printf("[Manager] Jobs without a received result:");
    for (size_t i = 0; i < job_count; ++i) {
        if (jobs[i].dispatched && !jobs[i].received) {
            printf(" %" PRIu32, jobs[i].id);
            ++missing;
        }
    }
    if (missing == 0) printf(" none");
    printf("\n[Manager] Results received: %zu/%zu\n", job_count - missing, job_count);
    if (manager_interrupted) {
        printf("[Manager] Stopped after interruption.\n");
        return_code = 130;
    } else {
        return_code = missing == 0 ? 0 : 2;
    }

cleanup:
    if (job_write_fd >= 0) {
        (void)close(job_write_fd);
        job_write_fd = -1;
        job_pipe[1] = -1;
    }
    if (job_pipe[0] >= 0) (void)close(job_pipe[0]);
    if (job_pipe[1] >= 0) (void)close(job_pipe[1]);
    if (result_pipe[0] >= 0) (void)close(result_pipe[0]);
    if (result_pipe[1] >= 0) (void)close(result_pipe[1]);
    if (live_worker_count(&workers) > 0) {
        terminate_live_workers(&workers, SIGTERM);
        for (;;) {
            int status = 0;
            pid_t pid = waitpid(-1, &status, 0);
            if (pid > 0) {
                WorkerInfo *worker = find_worker(&workers, pid);
                if (worker != NULL) {
                    worker->alive = false;
                    worker->wait_status = status;
                }
                continue;
            }
            if (pid < 0 && errno == EINTR) continue;
            break;
        }
    }
    if (results != NULL) (void)fclose(results);
    free(workers.items);
    free(jobs);
    return return_code;
}
