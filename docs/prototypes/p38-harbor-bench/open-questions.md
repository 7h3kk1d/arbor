# p38 — Open questions

Running list. Resolved entries are struck through in place with a date.

- **A monorepo git arm (the user, 2026-12-01: "we should note this for future versions").**
  One repository, every package a directory, one version of everything, atomic cross-package
  changes. Many teams work this way to avoid submodules. It should be a required arm, so a
  "better than git" result does not rest on the submodule setup.
- **Credentials inside Harbor.** The swarm's agents are `claude -p` processes in the task
  container and need `ANTHROPIC_API_KEY` (or `CLAUDE_CODE_OAUTH_TOKEN`) passed in; the local runs
  use the user's login. Until then Harbor validates the plumbing (oracle) and the runs are made
  locally with the same orchestrator.
- **Live messaging.** Requests and messages wait for the recipient's next task. If agents block
  on each other, a live channel (CooperBench's Redis) may be needed.
- **Is p38-language accuracy comparable to anything?** Published DABench numbers are for Python
  with pandas and scipy. Ours measure the arms against each other, not against those.
- **The pasted-answer check is a heuristic.** It catches a number typed into the answer, not one
  typed into a helper the answer calls.
- **What counts as lost work in arbor?** In git it is work never committed or pushed. In arbor a
  maintainer's checkout is published by existing, so the git arm has a failure mode arbor does
  not; the score reports both git numbers (main and working copy).
- **The agents' README differs in length** (arbor's command reference is longer than git's,
  which models know already). Does that cost the arbor arm turns?
