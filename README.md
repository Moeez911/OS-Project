# Multi-Process Job Runner with Worker Recovery

A C11 / POSIX Operating Systems lab project (M6, Medium) for Ubuntu Linux. One manager process distributes independent jobs to a configurable pool of child workers, collects results through IPC pipes, detects worker failures with waitpid(), and starts replacement workers.

## Documentation

- Project guide: docs/PROJECT_GUIDE.md
- Technical design: docs/DESIGN.md
- Testing: docs/TESTING.md
- Viva preparation: docs/VIVA_GUIDE.md
- Original Codex task specification: CODEX_TASK.md

## Requirements

- Ubuntu Linux (or another Linux distribution with POSIX process APIs)
- GCC, Make and Bash

Install build tools:

    sudo apt update
    sudo apt install build-essential make

## Build and run

    make
    ./jobrunner --help
    ./jobrunner -j tests/jobs.txt -w 4 -o results.txt

Worker count must be between 1 and 8. Each job line uses the format ID TYPE ARGUMENT:

    # ID TYPE ARGUMENT
    1 PRIME 200000
    2 SUM tests/numbers.txt
    3 SLEEP 2

- PRIME n counts primes in the inclusive range 1..n (maximum 10,000,000).
- SUM file adds whitespace-separated signed 64-bit integers in a text file. The path is relative to the current working directory and must fit in 47 characters.
- SLEEP seconds pauses for 0..3600 seconds.

Blank lines and lines beginning with # are ignored. IDs must be unique positive 32-bit integers.

## Test

    make test

The suite exercises worker counts 1, 2, 4 and 8; a 300-job stress run; all job types; empty input; duplicate IDs; SUM errors; injected and real worker failure/replacement; missing-result reporting; manager interruption and worker cleanup; and pipe setup failure cleanup.

## Worker recovery demo

    JOBRUNNER_TEST_CRASH_JOB=2 ./jobrunner -j tests/recovery_jobs.txt -w 2 -o recovery-results.txt

This test-only environment variable makes the worker that consumes job 2 exit before returning a result. The manager should detect the exit, start a replacement, continue remaining work and report job 2 as missing. Exit status 2 is expected because one submitted job has no result.

## Failure semantics

A worker can die after taking a job but before sending its result. The manager can identify that a result is missing, but cannot know whether the operation completed just before the worker died. This implementation reports missing jobs; it does not claim exactly-once execution or automatically retry ambiguous in-flight jobs.

## Pipe and signal hardening

Workers restore default SIGINT and SIGTERM dispositions after `fork()`, so manager shutdown can terminate and reap them. Job and result records are each sent with one write no larger than `PIPE_BUF`; the manager buffers result bytes until complete records are available and rejects a partial record only after result-pipe EOF. Pipe setup errors use the manager cleanup path to close every descriptor that was opened.

## Clean

    make clean
