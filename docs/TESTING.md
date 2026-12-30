# Testing and Verification

## Build and test

    make clean
    make
    make test

The project was compiled in a Linux environment with GCC 14.2.0. The build was also tested with -Werror and AddressSanitizer/UndefinedBehaviorSanitizer enabled.

## Automated coverage

- Normal execution with 1, 2, 4 and 8 workers.
- PRIME, SUM and SLEEP result values.
- A 300-job stress run to exercise result-pipe buffering.
- Empty input and clean worker shutdown.
- Duplicate job ID rejection.
- Missing SUM file returned as a job-level error result.
- Malformed SUM input returned as a job-level error result.
- Deterministic worker termination before a result is sent.
- Replacement worker creation.
- Missing-result reporting.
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

## Performance comparison

Run the same CPU-heavy job file with 1, 2, 4 and 8 workers and record elapsed time. Multi-process execution is not guaranteed to be faster for small tasks because process creation, scheduling and IPC have overhead.

## Evidence integrity

Only call a scenario passed after executing it. Preserve terminal output or screenshots if the instructor asks for evidence. Never invent expected output and present it as measured output.
