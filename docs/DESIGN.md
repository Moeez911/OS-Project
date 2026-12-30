# Technical Design

## Design goals

The project uses one manager and a configurable pool of worker processes. The manager owns job parsing, dispatch, result aggregation and process supervision. Two anonymous pipes carry fixed-size job and result records.

## Manager state

The manager keeps an array of parsed Job entries. Each entry records its ID, type, argument, source line, whether it was dispatched and whether a result was received.

A separate worker table stores PID, liveness, completed-result count and wait status. Worker entries remain in the table after exit so delayed result records can still be attributed to their PID.

The manager matches results by job ID. It does not guess which worker consumed a pending job because all workers share the same pipe.

## Event loop and dispatch

The manager initially sends up to K jobs. It then waits for result-pipe activity with poll() and a short timeout. Each result received gives the manager an opportunity to dispatch another job. The timeout lets it call waitpid(..., WNOHANG) periodically, even when no result has arrived. Each JobRecord is sent by one write() call. JobRecord is compile-time checked to fit within PIPE_BUF, and any short write is treated as an error rather than resumed with a second write that could split framing.

If a worker exits abnormally while work may remain, and the live-worker count is below K, the manager creates a replacement. A replacement also receives access to the shared job pipe.

Once every job has been dispatched, the manager closes the job-pipe write end. Workers consume records already in the pipe and then observe EOF. After all children exit, the manager closes its own result-pipe write descriptor and drains remaining records.

## Why poll() is used

A blocking read on the result pipe alone could leave the manager asleep if a worker dies without sending a result. poll() waits with a timeout, so the manager can inspect child statuses through waitpid() even when the result pipe is quiet.

## Fixed-size IPC protocol

A pipe is a byte stream, not a message queue. Fixed-size structures give the application a predictable protocol. Both JobRecord and ResultRecord are compile-time checked to fit within PIPE_BUF. Writers send one complete record per write() call. The manager buffers result bytes across reads until a complete record is available. Any leftover bytes are rejected only when result-pipe EOF confirms the stream has ended.

## Descriptor ownership

| Process | Job read | Job write | Result read | Result write |
|---|---|---|---|---|
| Manager | Keeps open so replacement children inherit it | Closes after all jobs are dispatched | Reads results | Keeps open while replacement workers may be created |
| Worker | Reads jobs | Closes immediately | Closes immediately | Writes results |

An unnecessary job-pipe write descriptor prevents workers from seeing EOF. An unnecessary result-pipe write descriptor prevents the manager from observing result-pipe EOF. Every process must close descriptors it does not use.

## Failure semantics

A worker can read a job and die before sending a result. Since all workers share one read pipe, the manager cannot reliably map a failed worker to one specific outstanding job. It marks a job complete only after a valid result arrives. At shutdown, dispatched jobs without results are listed.

No exactly-once guarantee is claimed. Retrying ambiguous in-flight work can duplicate an operation if it completed just before the worker died.

## Error handling

- Invalid job input is rejected before worker creation.
- If either pipe creation or result-pipe configuration fails, the common cleanup path closes every descriptor that was opened before returning.
- A job-specific failure, such as a missing SUM file, is returned as an error result.
- A worker-level failure is detected using waitpid().
- Unexpected or duplicate result records are treated as a protocol error.
- Manager interruption stops dispatch, closes the job pipe, sends SIGTERM to live workers and reaps children. Each worker restores default SIGINT and SIGTERM dispositions after fork(), so inherited manager handlers cannot prevent termination.

## Exit codes

- 0: every submitted job produced a result record. A job result may still contain a job-level ERROR status.
- 2: at least one dispatched job produced no result, or the CLI/input was invalid.
- 1: manager or system-level failure.
- 130: manager interruption.
