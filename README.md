# Multi-Process Job Runner with Worker Recovery

A C / POSIX Operating Systems lab project (M6, Medium) for Ubuntu Linux.

The application uses one manager process and a configurable pool of worker processes. The manager distributes jobs through a pipe, collects results through a second pipe, records execution details, detects worker failures with `waitpid()`, starts replacement workers, and reports jobs for which no result was received.

## Project documents

- [Project specification and learning guide](docs/PROJECT_GUIDE.md)
- [Codex implementation instructions](CODEX_TASK.md)
- [Testing plan](docs/TESTING.md)

## Target platform

- Ubuntu Linux, GCC, C11/GNU11 and Make
- POSIX/Linux process APIs: `fork()`, `pipe()`, `read()`, `write()`, `close()`, `waitpid()`, signals and file I/O

## Planned usage

```bash
make
./jobrunner -j jobs.txt -w 4 -o results.txt
```

This is the planned CLI; the final README and `--help` must reflect the actual implementation.

## Required job types

- `PRIME n`: count primes in 1..n.
- `SUM file`: sum integer values in a text file.
- `SLEEP s`: sleep for the specified number of seconds.

## Core behaviour

1. Read and validate jobs.
2. Start 1–8 worker child processes.
3. Send fixed-size job records (at most 64 bytes) through a shared job pipe.
4. Return fixed-size result records through a separate result pipe.
5. Record job ID, worker PID, result and elapsed time.
6. Detect worker termination with `waitpid()` and replace workers while undispatched work remains.
7. Report jobs with no valid result received.
8. Close descriptors and reap all children during shutdown.

## Failure semantics

A worker may die after taking a job but before returning its result. The manager must report jobs with no received result. Do not claim exactly-once execution or guaranteed retry of an ambiguous in-flight job unless a separately designed and tested acknowledgement/retry protocol is implemented.
