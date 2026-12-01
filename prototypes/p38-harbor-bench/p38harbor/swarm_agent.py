"""p38: the benchmark swarm as a Harbor agent.

    PYTHONPATH=prototypes/p38-harbor-bench harbor run -p TASKS \
        -a p38harbor.swarm_agent:SwarmAgent --ak vcs=arbor   (or vcs=git)

One trial is a whole swarm: scripts/bench.py runs inside the task container
(built by the adapter: p38, Claude Code, python, git, the data) with several
`claude -p` workers, and leaves its run directory in /logs/agent/run, where
the verifier scores it. The agent loop is the orchestrator's, not Harbor's;
Harbor provides the sandbox, the timeout, the verifier and the job records.
"""
import os
import shlex
from pathlib import Path

from harbor.agents.base import BaseAgent
from harbor.environments.base import BaseEnvironment
from harbor.models.agent.context import AgentContext

BENCH = "/opt/arbor/prototypes/p38-harbor-bench"


class SwarmAgent(BaseAgent):
    def __init__(self, *args, vcs: str = "arbor", minutes: int | None = None, **kwargs):
        if vcs not in ("arbor", "git"):
            raise ValueError(f"vcs must be arbor or git, not {vcs}")
        self.vcs = vcs
        self.minutes = minutes
        super().__init__(*args, **kwargs)

    @staticmethod
    def name() -> str:
        return "p38-swarm"

    def version(self) -> str:
        return "p38"

    async def setup(self, environment: BaseEnvironment) -> None:
        await environment.exec("mkdir -p /logs/agent && chown -R bench /logs/agent", user="root")
        r = await environment.exec(f"{BENCH}/_build/default/bin/p38.exe --help >/dev/null 2>&1; claude --version", user="bench")
        self.logger.info(f"p38 swarm: {getattr(r, 'stdout', '')}")

    async def run(self, instruction: str, environment: BaseEnvironment, context: AgentContext) -> None:
        env = {k: v for k, v in os.environ.items() if k in ("ANTHROPIC_API_KEY", "ANTHROPIC_BASE_URL", "CLAUDE_CODE_OAUTH_TOKEN")}
        cfg = "/opt/bench/config.json"
        if self.minutes:
            # a shorter run: the orchestrator's deadline (the task's agent timeout still applies)
            await environment.exec(
                f"python3 -c \"import json;c=json.load(open('{cfg}'));c['minutes']={int(self.minutes)};"
                f"json.dump(c,open('/tmp/config.json','w'))\"", user="bench")
            cfg = "/tmp/config.json"
        cmd = (f"cd {BENCH} && python3 scripts/bench.py {cfg} /logs/agent/run --vcs {shlex.quote(self.vcs)} "
               f"> /logs/agent/bench.log 2>&1")
        r = await environment.exec(cmd, env=env, user="bench", timeout_sec=None)
        self.logger.info(f"bench exited {getattr(r, 'return_code', '?')}")
        score = Path(self.logs_dir) / "run" / "score.json"
        if score.exists():
            self.logger.info(score.read_text()[:2000])
