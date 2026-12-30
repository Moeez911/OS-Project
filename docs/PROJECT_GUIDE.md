# M6 — Multi-Process Job Runner with Worker Recovery

## 1. Project summary

This Linux command-line application executes independent jobs using child processes. The original process is the manager. It creates a configurable worker pool, gives workers jobs through a shared pipe, receives results through a second pipe, records results and supervises worker termination.

The project demonstrates process creation, inter-process communication (IPC), process lifecycle management, failure detection and resource cleanup.

## 2. Problem being solved

A single process can execute a collection of independent jobs one after another. This project distributes independent jobs among several child processes so different jobs can run concurrently. A manager process remains responsible for coordinating and monitoring the workers.

The second challenge is worker failure. A worker may terminate unexpectedly. The manager must detect and reap the dead child, start a replacement when work may remain, and report any job for which no result arrived.

## 3. Architecture

    jobs.txt
       |
       v
    +-----------------------------+
    |        MANAGER PROCESS      |
    | parse / dispatch            |
    | poll / collect results      |
    | waitpid / worker recovery   |
    | write results.txt           |
    +-----------------------------+
       |                       ^
       | Job pipe              | Result pipe
       v                       |
    +----------+----------+----------+
    |          |          |          |
    v          v          v          v
  Worker 1  Worker 2  Worker 3  Worker K

There are two unidirectional pipes:

- Job pipe: manager writes fixed-size JobRecord structures; all workers share the read end.
- Result pipe: workers write fixed-size ResultRecord structures; the manager owns the read end.

The manager keeps the job-pipe read descriptor open so replacement workers can inherit it through fork(). Each worker closes pipe ends it does not use. The manager keeps the result-pipe write end open while replacements may still be created, then closes it after all children exit. If pipe creation or result-pipe setup fails, the manager's common cleanup path closes every descriptor opened so far.

## 4. Input format and operations

Each non-comment line contains a unique job ID, an operation and one argument.

    # ID TYPE ARGUMENT
    1 PRIME 200000
    2 SUM tests/numbers.txt
    3 SLEEP 2

| Operation | Meaning |
|---|---|
| PRIME n | Count primes in the inclusive range 1..n; n is limited to 10,000,000. |
| SUM file | Add whitespace-separated signed 64-bit integers from a text file. |
| SLEEP s | Sleep for s seconds; s is limited to 3,600. |

SUM paths are one token, have no whitespace and are limited to 47 characters. Paths are relative to the current working directory.

## 5. Execution lifecycle

1. main.c parses command-line options and validates worker count.
2. The manager loads and validates the entire job file before forking.
3. The manager opens the results file and creates two pipes.
4. It creates K workers with fork().
5. The manager sends an initial batch of jobs through the job pipe.
6. A worker reads one job record, executes it, measures elapsed time and sends a result record.
7. The manager uses poll() to wait for result-pipe activity. It accumulates bytes across reads until full result records are available, matches each result to its job ID and writes a human-readable line to results.txt. A trailing partial record is rejected only after EOF.
8. The manager periodically calls waitpid(..., WNOHANG). An abnormal exit is recorded and a replacement is created if work may remain and the live worker count is below K.
9. When all jobs have been dispatched, the manager closes the job-pipe write end. Workers finish queued jobs and then observe EOF.
10. The manager reaps all workers, closes its own result-pipe write descriptor, drains remaining results and prints worker statistics and missing jobs.

## 6. What happens when a worker crashes?

waitpid() returns the PID and exit status of the terminated child. The manager marks that worker as no longer alive. If work may remain and the number of live workers is below the configured pool size, it starts a replacement.

The manager tracks dispatched jobs and received results, not a guessed worker-to-job assignment. All workers read from the same job pipe, so the manager does not know which worker consumed a pending record until a result identifies the job ID.

At final reporting, every dispatched job without a valid result is listed as missing. A worker may die after performing an operation but before sending its result. Without a durable acknowledgement protocol, the manager cannot know whether the operation completed. This implementation does not promise exactly-once execution and does not automatically retry ambiguous in-flight jobs.

## 7. IPC record formats

### JobRecord

The job record is exactly 64 bytes on the target Linux ABI:

| Field | Type | Purpose |
|---|---|---|
| job_id | uint32_t | Unique job identifier |
| type | uint32_t | PRIME, SUM or SLEEP code |
| numeric_arg | int64_t | PRIME bound or SLEEP duration |
| path[48] | char[48] | SUM file path; unused for other types |

A compile-time assertion prevents the structure from exceeding the assignment's 64-byte limit.

### ResultRecord

| Field | Type | Purpose |
|---|---|---|
| job_id | uint32_t | Original job identifier |
| worker_pid | int32_t | PID of the worker returning the result |
| type | uint32_t | Original job type |
| status | int32_t | Zero for success; errno-style code for an error |
| value | int64_t | Prime count, sum or sleep duration |
| elapsed_ns | uint64_t | Execution time in nanoseconds |
| message[80] | char[80] | Human-readable status |

Both records are compile-time checked to fit within PIPE_BUF. Each writer sends one complete record in one write() call, and unexpected short writes are errors. The manager still buffers result bytes until a complete record is available because a pipe is a byte stream.

## 8. Source code map

| File | Responsibility |
|---|---|
| src/main.c | Parse -j, -w, -o and --help. |
| src/manager.c | Parse jobs, create pipes/workers, dispatch, collect results, detect failures, replace workers and report. |
| src/worker.c | Worker loop: read a job, execute it and write a result. |
| src/jobs.c | Prime sieve, integer summation and sleep implementation. |
| src/protocol.c | Fixed-record pipe I/O, monotonic clock and operation names. |
| include/jobrunner.h | Shared records, constants and function declarations. |

## 9. Important functions

- main(): validates CLI options and calls manager_run().
- manager_run(): owns descriptors and the manager lifecycle.
- load_jobs(): validates job lines before workers are started.
- spawn_worker(): calls fork(); the child enters worker_loop(), and the parent records the PID.
- dispatch_one(): converts a parsed job into JobRecord and writes it to the job pipe.
- worker_loop(): receives jobs, calls execute_job() and sends results.
- execute_job(): selects the operation and measures duration.
- run_prime(): uses the Sieve of Eratosthenes.
- run_sum(): parses signed integers and detects invalid tokens and 64-bit overflow.
- run_sleep(): uses nanosleep(), resuming after EINTR.
- reap_and_recover(): calls waitpid() and creates replacement workers after abnormal exits.
- consume_result_record(): matches a result to the job, updates worker statistics and writes results.

## 10. OS concepts and where they are used

| Concept / API | Use in this project |
|---|---|
| Process | Manager and workers have separate address spaces. |
| fork() | Creates worker child processes. |
| Pipe / IPC | Transfers jobs and results between processes. |
| read() | Workers receive jobs; manager receives results. |
| write() | Manager sends jobs; workers send results. |
| close() | Releases descriptors and allows EOF to reach readers. |
| waitpid() | Reaps children, obtains exit status and prevents zombies. |
| Exit status / signals | Distinguishes normal exit from crash or signal termination. |
| poll() | Waits for result-pipe activity with a timeout. |
| fcntl() | Makes result-pipe reads nonblocking. |
| sigaction() | Handles manager SIGINT/SIGTERM and ignores SIGPIPE. |
| kill() | Sends SIGTERM to workers during manager shutdown. |
| clock_gettime() | Measures duration with a monotonic clock. |
| nanosleep() | Implements SLEEP jobs. |
| File I/O | Reads job definitions and SUM data, then writes result records. |

Workers restore default SIGINT and SIGTERM dispositions after fork(). This is needed because signal dispositions are inherited, and manager handlers only set a flag rather than terminating the worker.

## 11. Build and run

    make
    ./jobrunner --help
    ./jobrunner -j tests/jobs.txt -w 4 -o results.txt

Worker count must be 1..8.

## 12. Failure-recovery demonstration

    JOBRUNNER_TEST_CRASH_JOB=2 ./jobrunner -j tests/recovery_jobs.txt -w 2 -o recovery-results.txt

This opt-in test hook makes the worker that consumes job 2 exit with status 86 before writing a result. The manager should detect the exit, start a replacement, continue remaining work and report job 2 as missing. Exit status 2 is expected for this intentionally incomplete run.

## 13. Limitations and future work

- This is an educational local process pool, not a production distributed task broker.
- SUM paths are limited to 47 characters because of the fixed job-record format.
- Ambiguous in-flight jobs are reported, not automatically retried.
- The manager reports a failed worker's in-flight job as missing; the design does not identify and retry that exact job.
- A future extension could add job claims and acknowledgements with at-least-once retry semantics. That may duplicate work and would need explicit idempotency handling.
- More workers do not guarantee a faster result. Process startup, IPC and workload size affect performance.
