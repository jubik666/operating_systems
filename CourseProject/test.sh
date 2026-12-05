#!/bin/sh
set -eu

DIR=$(mktemp -d)
trap 'rm -rf "$DIR"' EXIT HUP INT TERM

./dag_scheduler config.yaml > "$DIR/output"
grep -q 'DAG SUCCESS' "$DIR/output"
awk '/DONE A/ { done = 1 } /START B/ { if (!done) exit 1 }' "$DIR/output"
echo 'OK: valid DAG and semaphore'

cat > "$DIR/bad.yaml" <<'YAML'
max_parallel: 2
jobs:
  - id: A
    command: ["true"]
    depends_on: [B]
  - id: B
    command: ["true"]
    depends_on: [A]
YAML

if ./dag_scheduler "$DIR/bad.yaml" > "$DIR/output" 2>&1; then
    echo 'FAIL: cycle'
    exit 1
fi

grep -q 'Invalid DAG' "$DIR/output"
echo 'OK: cycle detected'

cat > "$DIR/bad.yaml" <<'YAML'
max_parallel: 2
jobs:
  - id: A
    command: ["true"]
    depends_on: []
  - id: B
    command: ["true"]
    depends_on: []
YAML

if ./dag_scheduler "$DIR/bad.yaml" > "$DIR/output" 2>&1; then
    echo 'FAIL: disconnected graph'
    exit 1
fi

grep -q 'disconnected' "$DIR/output"
echo 'OK: connectivity checked'

cat > "$DIR/bad.yaml" <<'YAML'
max_parallel: 2
jobs:
  - id: A
    command: ["sh", "-c", "sleep 0.1; exit 7"]
    depends_on: []
  - id: B
    command: ["sleep", "5"]
    depends_on: []
  - id: C
    command: ["echo", "BAD"]
    depends_on: [A, B]
YAML

if ./dag_scheduler "$DIR/bad.yaml" > "$DIR/output" 2>&1; then
    echo 'FAIL: failed job was ignored'
    exit 1
fi

grep -q 'DAG ABORTED' "$DIR/output"

if grep -q '^START C' "$DIR/output"; then
    echo 'FAIL: dependent job was started'
    exit 1
fi

echo 'OK: failure aborts DAG'
echo 'ALL TESTS PASSED'