#!/bin/bash
# One headless Claude Code worker in an arbor checkout (p35's solo baseline;
# p36's orchestrator starts several).
#
#   scripts/agent.sh CHECKOUT TASK_FILE [MODEL] [MINUTES]
#
# Isolation (the plan's "easy measures"): --restricted confines the file
# tools to the checkout and ignores user/project settings; Bash is allowed
# only for `p35 …`; no MCP servers; anything else that would prompt is
# denied. The worker's stream (stream-json) goes to CHECKOUT/../NAME.stream.jsonl;
# its first event lists its tools, which this script checks afterwards.
set -eu
here="$(cd "$(dirname "$0")/.." && pwd)"
co="$(cd "$1" && pwd)"
task="$(cat "$2")"
model="${3:-sonnet}"
minutes="${4:-20}"
name="$(basename "$co")"
out="$(dirname "$co")/$name.stream.jsonl"
bindir="$(dirname "$co")/.bin"
mkdir -p "$bindir"
ln -sf "$here/_build/default/bin/p35.exe" "$bindir/p35"
cp "$here/../../docs/prototypes/p35-agent-checkouts/agent-reference.md" "$co/README.md"

brief="You are working in an arbor checkout: the current directory. README.md there explains the
files, the language and the p35 command; read it first. Use only the files in this directory and
the p35 command. When you are done, end your final message with a section headed FRICTION listing
anything that was harder than it would have been in an ordinary codebase with git, or that you
had to work around: what you tried, what happened, what you expected."

cd "$co"
PATH="$bindir:$PATH" ARBOR_EVENTS="$(dirname "$co")/events.jsonl" \
  perl -e 'alarm shift; exec @ARGV' "$((minutes * 60))" \
  claude -p "$task" \
    --model "$model" \
    --restricted \
    --tools "Read,Edit,Write,Glob,Grep,Bash" \
    --allowedTools "Read" "Edit" "Write" "Glob" "Grep" "Bash(p35 *)" "Bash(p35)" \
    --permission-prompts none \
    --strict-mcp-config \
    --append-system-prompt "$brief" \
    --output-format stream-json --verbose \
    > "$out" || echo "worker exited with $? (124/142: time limit)"

# the launch check: the first event's tools must be exactly the allowed ones
python3 - "$out" <<'PY'
import json, sys
allowed = {"Read", "Edit", "Write", "Glob", "Grep", "Bash"}
with open(sys.argv[1]) as f:
    for line in f:
        e = json.loads(line)
        if e.get("type") == "system" and e.get("subtype") == "init":
            tools = set(e.get("tools", []))
            mcp = e.get("mcp_servers", [])
            extra = tools - allowed
            print("launch check:", "ok" if not extra and not mcp else f"UNEXPECTED tools {sorted(extra)} mcp {mcp}")
            break
PY
