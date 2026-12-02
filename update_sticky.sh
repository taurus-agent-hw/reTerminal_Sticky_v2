#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PY=""
for cand in "$ROOT/.venv/bin/python" python3.12 python3.13 python3.11 python3.14 python3.10 python3; do
  if command -v "$cand" >/dev/null 2>&1 || [[ -x "$cand" ]]; then
    PY="$cand"
    break
  fi
done
if [[ -z "$PY" ]]; then
  echo "[ERROR] Python 3.10-3.14 not found. Please install Python 3.12."
  exit 1
fi
exec "$PY" -X utf8 "$ROOT/scripts/update_sticky.py" "$@"
