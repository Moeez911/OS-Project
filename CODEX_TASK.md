# Codex Task — Build M6 Multi-Process Job Runner with Worker Recovery

Read `README.md` and `docs/PROJECT_GUIDE.md` completely before coding. Implement the project in this repository; do not stop at a plan or pseudocode.

## Goal

Build a complete, understandable, tested C program for Ubuntu Linux. A manager creates 1–8 worker child processes with `fork()`, distributes fixed-size jobs through one pipe, receives fixed-size results through a second pipe, writes results to a file, detects worker failure with `waitpid()`, starts replacement workers while undispatched work remains, and reports jobs for which no valid result arrived.

## Academic quality

This is a learning project. Use modular, readable C, meaningful identifiers, comments for OS-specific decisions, and explicit error handling. The student must be able to explain every function in a viva. Add detailed docs explaining modules, functions, system calls, data flow, pipe ownership, failure cases and trade-offs. Never invent test results. Run available tests; clearly state what could not be run and provide exact Ubuntu commands.

## Mandatory M6 requirements

1. One job per input line: job ID, job type and argument.
2. Implement `PRIME n` (count primes in 1..n), `SUM file` (sum integer values in a text file), and `SLEEP s`.
3. Manager creates K worker processes, K=1..8, using `fork()`.
4. One shared job pipe. Fixed-size job records must be <=64 bytes. Each job record is consumed by one worker.
5. A separate result pipe carries fixed-size worker results to manager.
6. Results file includes job ID, worker PID, result and elapsed time for every result received.
7. Detect terminated workers with `waitpid()`, inspect status, and create replacement workers while undispatched work remains.
8. Report all jobs for which no valid result was received.
9. After dispatch ends, close job pipe, let workers exit, wait for them all and print jobs completed per worker.
10. Build and run on Ubuntu with a Makefile.

## Engineering constraints

### Language and build
- C11 or GNU11, GCC and flags such as `-Wall -Wextra -Wpedantic`.
- Keep headers under `include/`, source under `src/`, tests under `tests/`, scripts under `scripts/`, docs under `docs/`.
- Provide `make`, `make test` and `make clean`.
- Avoid unnecessary external dependencies.

### Pipe protocol
- Define fixed-size job/result records in a shared header using explicit-width types and bounded arrays.
- Add compile-time assertions: job record <=64 bytes; result record <= `PIPE_BUF` where supported.
- A worker result should be emitted as one write call per complete record to preserve atomicity for records within `PIPE_BUF`; handle `EINTR`, and treat unexpected short writes as errors.
- Implement exact-record reads because pipes are byte streams and read calls may be short. Handle partial reads, EOF and `EINTR`.
- Validate all input lengths before copying. No unsafe string handling or shell command construction.
- Close unused descriptors in every process and document why this is essential for EOF.
- Do not treat binary structs as null-terminated strings.

### Manager lifecycle and event loop
- Track each worker PID, state and completed-job count.
- Track each submitted job by unique job ID and whether a valid result reached the manager.
- Reap all exited children, not just one, using a suitable `waitpid()` loop. Handle `EINTR` and `ECHILD`.
- Avoid deadlock if a worker dies while the manager waits for results. Use a robust event loop (for example `poll()` on the result pipe combined with nonblocking child reaping) and explain the design.
- Start a replacement only while undispatched jobs remain and the number of live workers is below K.
- Once all jobs have been dispatched, close the manager's job-pipe write descriptor. Workers consume queued jobs, observe EOF and exit.
- Drain result records and reap every child before final summary.
- Handle manager interruption: stop dispatching, close descriptors, terminate or gracefully stop workers as appropriate, reap children and exit without zombies.
- Never terminate the manager just because a worker failed.

### Failure semantics must be honest
A worker may die after taking a job but before returning its result. The assignment requires missing-result reporting and worker replacement; it does not define exactly-once retry.
- A job is complete only after its valid result record reaches the manager.
- Report every submitted job without a valid result.
- Replace dead workers while undispatched work remains.
- Do not claim exactly-once delivery or guaranteed retry for ambiguous in-flight work.
- Optional requeue must be explicitly documented as potentially duplicate (at-least-once) and tested. Do not add it unless correct and explainable.

### Input and job correctness
- Support blank lines and comments.
- Reject malformed lines, duplicate IDs, unknown types, invalid numeric ranges and overlong file paths with line-numbered diagnostics.
- Document and enforce maximum PRIME and SLEEP values.
- SUM must parse integers robustly, reject malformed tokens and detect arithmetic overflow.
- PRIME must handle boundary values correctly and use a suitable algorithm for documented limits.
- SLEEP must handle interrupted sleep correctly and return elapsed time.
- Never use `system()` or shell execution to perform jobs.

### CLI
Suggested interface:
```bash
./jobrunner -j jobs.txt -w 4 -o results.txt
```
Provide accurate `--help`, validate options and use nonzero exit codes for invalid input/fatal errors.

## Required deliverables

Create/update:
- `README.md`
- `CODEX_TASK.md`
- `Makefile`
- `.gitignore`
- `include/protocol.h` and other needed headers
- `src/*.c`
- `tests/*`
- `scripts/run_demo.sh`
- `docs/PROJECT_GUIDE.md`
- `docs/TESTING.md`
- `docs/DESIGN.md`
- `docs/VIVA_GUIDE.md`

Documentation must explain the purpose, workflow, modules/functions, every OS system call and why it is used, record formats, pipe descriptor ownership, worker detection/replacement, in-flight job semantics, build/run/test procedures and actual test evidence. Include viva questions and answers covering `fork()`, pipes, `waitpid()`, EOF, zombies, atomic writes and failure semantics.

## Testing

Automate:
- Build with warnings.
- Each job type.
- Worker counts 1, 2, 4 and 8.
- Empty input; malformed lines; duplicate IDs; unknown types.
- Missing/malformed SUM input.
- Output/job ID correctness and elapsed-time fields.
- Clean shutdown and complete reaping.
- Deterministic failure injection that makes a worker exit at a controlled point. Do not randomly kill workers during ordinary production runs.
- Replacement while undispatched work remains and missing-result reporting.
- Timeouts around tests to catch hangs.

If process-kill integration tests are unreliable in CI, separate deterministic tests from a documented manual failure procedure. Tests must not require root.

## Workflow

1. Inspect the current repository and preserve useful content.
2. State a concise plan.
3. Implement modularly.
4. Build with warnings and fix them.
5. Run tests and fix defects.
6. Review descriptor leaks, hangs, zombies, job accounting and unsafe parsing.
7. Update docs to match real code, not just intended behaviour.
8. Finish with a truthful summary of files changed, commands run, tests passed/failed and limitations.

Complete the implementation. Do not stop after planning.
