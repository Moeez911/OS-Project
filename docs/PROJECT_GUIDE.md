# M6 Project Guide — Multi-Process Job Runner with Worker Recovery

## 1. What are we building?

A command-line application that executes independent jobs using multiple Linux processes.

- **Manager:** reads jobs, creates workers, sends work, receives results, records output, monitors child processes and coordinates shutdown.
- **Worker:** a child created by `fork()`. It reads a job, performs the operation and returns a result.

This demonstrates process creation, inter-process communication (IPC), process lifecycle management, failure detection and clean shutdown.

## 2. Required behaviour from the M6 brief

1. A text file with one job per line: job number, job type and argument.
2. At least three operations:
   - `PRIME n`: count primes up to and including n.
   - `SUM file`: add numbers in a file.
   - `SLEEP s`: wait for s seconds.
3. Manager creates K workers, where K is configurable from 1 to 8, using `fork()`.
4. One job pipe is shared by workers. Job records are fixed-size and 64 bytes or less; each record is consumed by one worker.
5. A second pipe carries fixed-size result records back to the manager.
6. Results file records job number, worker PID, result and elapsed time for every result received.
7. Detect worker termination with `waitpid()`, inspect exit status and start a replacement worker.
8. At the end, list jobs for which no result was received.
9. Clean shutdown: close the job pipe, let workers exit, wait for them all and report how many jobs each worker completed.

## 3. End-to-end workflow

1. The manager parses and validates each job line.
2. It converts each job into a fixed-size record.
3. The manager writes the record to the job pipe.
4. One worker reads that record and executes it.
5. The worker builds a result record with job ID, PID, status, result and elapsed time.
6. The worker writes that record to the result pipe.
7. The manager reads the record, matches it to the original job ID, marks the job as having a result and appends a human-readable line to the results file.
8. The manager detects child termination with `waitpid()`. If a worker died while undispatched jobs remain, it starts a replacement.
9. Once all jobs are dispatched, the manager closes its job-pipe write end. Workers consume queued records, observe EOF and exit.
10. The manager drains result records, reaps all children and prints the final summary.

## 4. IPC design and correctness

### Job pipe
- Create with `pipe()` before forking.
- Manager writes; all workers read.
- Job records must be <= 64 bytes.
- Use a fixed-size structure and validate its size at compile time.
- Handle `EINTR`, partial reads and EOF.
- Close unused descriptors in each process. Workers close the write end; manager closes the read end.

### Result pipe
- Workers write; manager reads.
- Keep each result record <= `PIPE_BUF` and issue one write per record so concurrent workers cannot interleave records when the write is within the atomicity limit.
- Reads still need an exact-record routine because a pipe is a byte stream and reads can be short.
- Workers close the read end; manager closes the write end.
- Format fields explicitly; do not print binary structures as strings.

### Descriptor inheritance
After `fork()`, children inherit open descriptors. Every process must close pipe ends it does not use. An unnecessary open write descriptor can prevent readers from seeing EOF and cause a hang.

## 5. Worker failure and honest semantics

A worker may die after reading a job but before returning its result. The required specification asks the manager to detect worker failure, replace workers and list jobs with no result. It does not define exactly-once retry.

Therefore:
- Mark a job completed only when a valid result reaches the manager.
- List every submitted job with no valid result at shutdown.
- Start replacement workers while undispatched work remains.
- Do not claim an in-flight job was automatically retried unless a separately designed and tested claim/ack protocol exists.

An optional requeue mechanism may provide at-least-once execution but can duplicate work if the worker completed it before dying. Explain this trade-off if implemented.

## 6. Suggested input format

```text
# job_id TYPE argument
1 PRIME 200000
2 SUM data/numbers.txt
3 SLEEP 2
4 PRIME 50000
5 SLEEP 1
```

Ignore blank lines and comments. Reject duplicate IDs, unknown operations, missing/malformed arguments and paths that exceed the protocol capacity. Include line numbers in diagnostics. Document and enforce sensible numeric bounds.

## 7. Suggested result format

```text
job_id=1 worker_pid=4120 type=PRIME result=17984 elapsed_ms=42 status=OK
job_id=2 worker_pid=4121 type=SUM result=5230112 elapsed_ms=11 status=OK
```

The exact format may vary, but retain job ID, worker PID, result and elapsed time.

## 8. Suggested repository structure

```text
OS-Project/
├── README.md
├── CODEX_TASK.md
├── Makefile
├── include/
│   ├── protocol.h
│   └── job_types.h
├── src/
│   ├── main.c
│   ├── manager.c
│   ├── worker.c
│   ├── jobs.c
│   ├── protocol.c
│   └── util.c
├── tests/
├── scripts/
│   └── run_demo.sh
└── docs/
    ├── PROJECT_GUIDE.md
    ├── TESTING.md
    ├── DESIGN.md
    └── VIVA_GUIDE.md
```

This layout is a recommendation, not a requirement of the assignment.

## 9. Suggested module responsibilities

| Module | Responsibility |
|---|---|
| `main.c` | Parse CLI arguments and start the manager. |
| `manager.c` | Load jobs, manage workers, dispatch work, collect results, detect failures and summarize. |
| `worker.c` | Worker loop: read, execute and return result. |
| `jobs.c` | PRIME, SUM and SLEEP operations. |
| `protocol.c` | Fixed-size records and robust pipe I/O. |
| `util.c` | Timing, validation and common error helpers. |
| `protocol.h` | Shared job/result structures and constants. |

## 10. OS concepts and where they are used

- **Process:** manager and each worker have separate address spaces.
- **`fork()`:** creates worker child processes.
- **Pipe:** kernel byte stream for manager-to-worker jobs and worker-to-manager results.
- **IPC:** communication between separate processes using those pipes.
- **`waitpid()`:** collect child termination status and prevent zombies.
- **Exit status:** distinguish normal exit from signal termination.
- **File I/O:** read job definitions and persist results.
- **Signals:** failure testing can use `kill -9`, which cannot be caught or handled by the target.
- **Synchronization:** coordinate worker lifecycle and pipe protocols. Do not add pthread mutexes or semaphores without a genuine shared-thread requirement; M6 is primarily process- and pipe-based.

## 11. Planned CLI

```bash
make
./jobrunner --help
./jobrunner -j jobs.txt -w 4 -o results.txt
```

The final README must match the actual implemented options.

## 12. Testing plan

Test:
1. One worker and each operation.
2. Mixed jobs with multiple workers.
3. Worker counts 1, 2, 4 and 8.
4. Empty job file.
5. Invalid syntax, duplicate IDs and unknown job type.
6. Missing/malformed SUM file.
7. PRIME boundary cases and SUM positive/negative/zero values.
8. SLEEP with a valid duration.
9. Kill a worker during a long job with `kill -9 <worker_pid>`; confirm detection and replacement while undispatched work remains.
10. Confirm jobs without results are reported.
11. Confirm normal shutdown reaps all children.
12. Use timeouts to detect hangs and deadlocks.

Compare elapsed time for identical workloads with 1, 2, 4 and 8 workers. Do not promise linear speed-up.

## 13. Common mistakes

- Forgetting to close unused pipe ends.
- Assuming a single `read()` returns a complete record.
- Allowing workers to write partial/unframed results concurrently.
- Blocking forever while waiting for a worker that has died.
- Calling `waitpid()` only once when multiple children may have exited.
- Counting dispatch as successful completion.
- Claiming an ambiguous in-flight job was retried.
- Leaving children unreaped during shutdown.

## 14. Completion checklist

- [ ] Parse and validate jobs.
- [ ] Configure 1–8 workers.
- [ ] Create workers using `fork()`.
- [ ] Fixed job records <= 64 bytes.
- [ ] Job pipe and separate result pipe.
- [ ] PRIME, SUM and SLEEP.
- [ ] Results include job ID, worker PID, result and elapsed time.
- [ ] Detect exits with `waitpid()`.
- [ ] Start replacements when needed.
- [ ] Report missing results and per-worker counts.
- [ ] Correct descriptor closure and child reaping.
- [ ] Ubuntu Makefile, README, tests and report.
