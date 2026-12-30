#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
make
printf '\n--- Normal multi-worker run ---\n'
./jobrunner -j tests/jobs.txt -w 4 -o results.txt
printf '\n--- Result file ---\n'
cat results.txt
printf '\n--- Worker recovery demonstration ---\n'
printf 'A worker will deliberately exit after taking job 2. This is test-only.\n'
set +e
JOBRUNNER_TEST_CRASH_JOB=2 ./jobrunner -j tests/recovery_jobs.txt -w 2 -o test-results.txt
status=$?
set -e
printf 'Recovery demo exit status: %s (2 means one result was intentionally missing)\n' "$status"
cat test-results.txt
