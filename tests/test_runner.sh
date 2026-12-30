#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
TMP="$ROOT/tests/tmp"
rm -rf "$TMP"
mkdir -p "$TMP"
fail() { echo "TEST FAILED: $*" >&2; exit 1; }

for workers in 1 2 4 8; do
    timeout 20s ./jobrunner -j tests/jobs.txt -w "$workers" -o "$TMP/results-$workers.txt" >"$TMP/run-$workers.log" 2>&1 || fail "normal run with $workers workers"
    grep -q 'Results received: 6/6' "$TMP/run-$workers.log" || fail "missing success summary for $workers workers"
    [[ "$(grep -c '^job_id=' "$TMP/results-$workers.txt")" -eq 6 ]] || fail "wrong result count for $workers workers"
done

for id in $(seq 1 300); do printf '%s PRIME 10000\n' "$id"; done > "$TMP/stress.jobs"
timeout 30s ./jobrunner -j "$TMP/stress.jobs" -w 8 -o "$TMP/stress.results" >"$TMP/stress.log" 2>&1 || fail "300-job stress run"
[[ "$(grep -c '^job_id=' "$TMP/stress.results")" -eq 300 ]] || fail "stress result count"
grep -q 'Results received: 300/300' "$TMP/stress.log" || fail "stress summary"

grep -q 'type=PRIME status=OK result=17984' "$TMP/results-4.txt" || fail "PRIME result incorrect"
grep -q 'type=SUM status=OK result=32' "$TMP/results-4.txt" || fail "SUM result incorrect"
grep -q 'type=SUM status=OK result=78' "$TMP/results-4.txt" || fail "second SUM result incorrect"
grep -q 'type=SLEEP status=OK result=1' "$TMP/results-4.txt" || fail "SLEEP result missing"

: > "$TMP/empty.jobs"
timeout 10s ./jobrunner -j "$TMP/empty.jobs" -w 2 -o "$TMP/empty.results" >"$TMP/empty.log" 2>&1 || fail "empty job file"
grep -q 'Results received: 0/0' "$TMP/empty.log" || fail "empty summary"

if ./jobrunner -j tests/invalid_jobs.txt -w 2 -o "$TMP/invalid.results" >"$TMP/invalid.log" 2>&1; then
    fail "duplicate ID input was accepted"
fi
grep -q 'duplicate job ID' "$TMP/invalid.log" || fail "duplicate ID diagnostic missing"

cat > "$TMP/missing-sum.jobs" <<'JOBS'
1 SUM tests/does-not-exist.txt
JOBS
timeout 10s ./jobrunner -j "$TMP/missing-sum.jobs" -w 1 -o "$TMP/missing-sum.results" >"$TMP/missing-sum.log" 2>&1 || fail "missing SUM execution"
grep -q 'type=SUM status=ERROR' "$TMP/missing-sum.results" || fail "SUM error record missing"

printf '5 not-an-integer\n' > "$TMP/malformed-sum.txt"
printf '1 SUM tests/tmp/malformed-sum.txt\n' > "$TMP/malformed-sum.jobs"
timeout 10s ./jobrunner -j "$TMP/malformed-sum.jobs" -w 1 -o "$TMP/malformed-sum.results" >"$TMP/malformed-sum.log" 2>&1 || fail "malformed SUM execution"
grep -q 'type=SUM status=ERROR' "$TMP/malformed-sum.results" || fail "malformed SUM error record missing"

set +e
JOBRUNNER_TEST_CRASH_JOB=2 timeout 20s ./jobrunner -j tests/recovery_jobs.txt -w 2 -o "$TMP/recovery.results" >"$TMP/recovery.log" 2>&1
status=$?
set -e
[[ "$status" -eq 2 ]] || fail "recovery run should return 2 because one result is intentionally missing (got $status)"
grep -q 'Worker failure detected; starting a replacement' "$TMP/recovery.log" || fail "replacement worker was not started"
grep -q 'Jobs without a received result:.*2' "$TMP/recovery.log" || fail "missing job 2 not reported"
grep -q 'Results received: 4/5' "$TMP/recovery.log" || fail "recovery result count incorrect"

if pgrep -x jobrunner >/dev/null 2>&1; then
    fail "jobrunner process remains after tests"
fi
echo "All tests passed (worker counts 1,2,4,8; 300-job stress; job types; validation; recovery; shutdown)."
