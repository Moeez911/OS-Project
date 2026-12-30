# Testing and Verification

## Build and test

    make clean
    make
    make test

Run the commands above from the repository root. The verification record at the end of this document is updated only with commands actually run for this revision.

## Automated coverage

- Normal execution with 1, 2, 4 and 8 workers.
- PRIME, SUM and SLEEP result values.
- A 300-job stress run to exercise result-pipe buffering.
- Empty input and clean worker shutdown.
- Duplicate job ID rejection.
- Missing SUM file returned as a job-level error result.
- Malformed SUM input returned as a job-level error result.
- Deterministic worker termination before a result is sent.
- SIGKILL of a live worker, followed by failure detection and replacement.
- Replacement worker creation.
- Missing-result reporting.
- SIGTERM interruption of the manager during a long SLEEP job, including prompt child cleanup.
- Result-pipe setup failure and manager descriptor cleanup.
- Worker process cleanup after test runs.

The automated suite prints a single success line only after these checks complete.

## Test-only failure injection

    JOBRUNNER_TEST_CRASH_JOB=2 ./jobrunner -j tests/recovery_jobs.txt -w 2 -o recovery-results.txt

The worker that reads job 2 exits with status 86 before sending a result. The manager should detect the exit, start a replacement and complete the other jobs. The final summary should report 4/5 results and list job 2 as missing. Exit status 2 is expected for this deliberately incomplete run.

Do not set JOBRUNNER_TEST_CRASH_JOB during normal execution.

## Manual SIGKILL test

Start a workload with long SLEEP operations and enough jobs. Identify a worker PID from manager output. From another terminal, run:

    kill -9 <worker-pid>

The manager should report abnormal termination and create a replacement when work remains. The final missing-job report depends on whether the killed worker sent its result before termination.

The automated suite also performs a controlled SIGKILL run with one worker and queued jobs. It checks signal detection, replacement creation, the missing job ID and the final result count. A separate interruption test sends SIGTERM to the manager during a 30-second SLEEP and checks that the manager exits promptly and the worker PID is gone.

## Pipe framing and cleanup

JobRecord and ResultRecord each fit within PIPE_BUF and are written with one write() call. The manager's result reader retains bytes across reads and processes only complete records. Any trailing partial record is considered malformed only after the writer ends and the manager observes EOF. The automated setup-failure case limits open descriptors so creation of the second pipe fails, then checks that the manager exits with a diagnostic through its common cleanup path.

## Verification record

Observed on 2026-12-30 in the reconciliation workspace:

- `make clean` — successful.
- `make` — successful with the repository's warning flags; no compiler warnings were printed.
- `make test` — printed `All tests passed`. This covered worker counts 1, 2, 4 and 8, 300-job stress, job types and input validation, deterministic worker failure/replacement, real worker SIGKILL/replacement and missing-result reporting, manager SIGTERM cleanup, the forced second-pipe setup failure, and the test runner's no-leftover-`jobrunner` check.
- `scripts/run_demo.sh` — successful. The normal demo returned 6/6 results; the intentional crash demonstration returned its expected status 2 and reported 4/5 results with job 2 missing.
- AddressSanitizer/UndefinedBehaviorSanitizer build and `make test` — successful with `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and `UBSAN_OPTIONS=halt_on_error=1`.
- Leak detection was disabled for the sanitizer run; LeakSanitizer behavior was not verified.
- `git diff --check` — successful after the final documentation edits.

These are observed outcomes for this environment, not claims about other platforms or toolchains.

## Performance comparison

Run the same CPU-heavy job file with 1, 2, 4 and 8 workers and record elapsed time. Multi-process execution is not guaranteed to be faster for small tasks because process creation, scheduling and IPC have overhead.

## Evidence integrity

Only call a scenario passed after executing it. Preserve terminal output or screenshots if the instructor asks for evidence. Never invent expected output and present it as measured output.
