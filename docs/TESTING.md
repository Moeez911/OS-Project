# Testing Plan

Record actual commands and outputs after implementation. Do not mark a test passed unless it was run.

## Required scenarios

- [ ] Build with compiler warnings enabled.
- [ ] PRIME, SUM and SLEEP return correct results.
- [ ] Worker counts 1, 2, 4 and 8.
- [ ] Empty job file.
- [ ] Invalid syntax, duplicate IDs and unknown job type.
- [ ] Missing/malformed SUM file.
- [ ] Worker failure while undispatched work remains.
- [ ] Missing-result reporting for an interrupted in-flight job.
- [ ] Clean shutdown and complete child reaping.
- [ ] Timeout-based deadlock checks.

## Manual failure demonstration

1. Prepare a workload with a long-running SLEEP job and enough additional jobs to keep work undispatched.
2. Identify a worker PID from manager output.
3. In another terminal, run `kill -9 <worker-pid>`.
4. Confirm the manager detects and reaps the worker, then starts a replacement while undispatched work remains.
5. Confirm the final summary lists submitted jobs for which no result arrived.
6. Confirm the manager exits and no worker child remains.

Only perform after worker PIDs are visible in program output. Record the actual output in the final report.
