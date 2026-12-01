#!/usr/bin/env python3
"""p38: the benchmark orchestrator. InfiAgent-DABench by a swarm, in arbor or in git.

    scripts/bench.py CONFIG.json RUN_DIR [--vcs arbor|git]

The swarm's scheduler (swarm.py's Run: the board, readiness, retries, merge
batches, the meta-analyzer, the observatory) with two version controls behind
it. Everything the agents see is the same in both arms except one section of
their brief and their reference, and the git command in the shell:

    arbor   each package is a party (p38 init); contributions are p38 board
            propose + a maintainer's p38 merge; releases are p38 release;
            dependencies are grafts (p38 graft deps/NAME PATH@vN)
    git     each package is a bare repo (RUN_DIR/git/NAME.git) and its
            maintainer's clone; contributions are a pushed branch + p38 board
            propose + the maintainer's git merge; releases are tags vN;
            dependencies are submodules at deps/NAME checked out at a tag.
            p38 is only the compiler and test runner over the files (each clone
            gets p38 init; .arbor/, ~wires and README.md are gitignored)
    mono    git with every package a directory of one repository (RUN_DIR/git/
            mono.git): no versions, everyone on main; contributions are pushed
            branches merged by the package's steward, who pushes main

v2 (config "style": "shared", runs/make_dabench2.py): a steward per package and
analysts who steward nothing, so every analyst's work is a contribution.

Packages: libraries (csv, table, stats, …) maintained by library agents, and
one analysis package per dataset maintained by its analyst, holding data/*.csv
and the answers (answers/qID, a Text term computing DABench's @name[value]).
"""
import json, os, pathlib, re, shutil, subprocess, sys, time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import swarm  # noqa: E402

HERE = swarm.HERE
P38 = swarm.P36
DOCS = HERE.parent.parent / "docs/prototypes/p38-harbor-bench"

# ---- the agents' brief: shared, then one VCS section --------------------------------

SHARED = """You are one of several agents answering data-analysis questions together, by writing
programs in a small typed functional language (README.md: read its language sections first).
The work is split into packages. Library packages (csv, table, stats, …) hold reusable
functions; each dataset has an analysis package holding its data (data/NAME.csv is the term
data/NAME, the file's text) and its answers. You maintain: {pkg}.

An answer is a term answers/qID of type Text whose value is exactly the line the question's
format asks for, e.g. "@mean_fare[34.65]" (several parts: "@a[1.00] @b[2.00]"). It must be
computed from data/… through functions, never typed in: an answer whose value appears literally
in its file scores zero. Check it with p38 status answers/qID.

Libraries are shared code: put a function where everyone who needs it can use it, and use
what is there before writing your own. Every library function comes with tests: expect terms
(README.md, "Tests") that check it on small inputs you can work out by hand. A maintainer
releases only with every test passing. If a library lacks something you need, either ask its
maintainer (p38 board request PKG 'what' 'why') and carry on with other work, or add it
yourself in a clone of that library and propose it (the task you are on says how).

The board: p38 board lists your tasks; p38 board all [PKG] lists every task (done ones too, one package's with PKG); p38 board show ID, claim ID, comment ID 'TEXT', done ID
'EVIDENCE' (done ID --no-change 'WHY' if nothing needed doing). Messages: p38 board msg AGENT
'TEXT' sends one; p38 board inbox shows yours (new ones are also at the top of each task). The
agents are named after what they maintain: {agents}.

The shell runs only {commands}, one command per call: no &&, ;, pipes, loops, cd, heredocs
or redirects (they are refused and cost a turn). Create and edit files with your file tools.
Put free text in single quotes, or write it to a file and pass -F FILE.

Friction is a deliverable: whenever the tools made something harder than it should be, or you
worked around them, run p38 friction 'what you tried, what happened, what you expected'. End
your final message with a short FRICTION section."""

ARBOR = """Version control here is arbor. Every edit is part of your current change (p38 status
takes it in; p38 describe 'WHY' says what it is for). Nothing you do can overwrite anyone
else's work. Dependencies are grafted at a release: p38 graft lists the packages beside yours
and their releases; p38 graft deps/NAME {parties}/NAME@vN grafts one (again to move to another
release); p38 status deps/NAME says whether a newer release is out. A library maintainer
releases with p38 release. If your task changes a package you do not maintain, this checkout is
your clone of it: finish with p38 board propose ID, and its maintainer merges it (p38 merge PATH
'WHY'). Before changing what others use, p38 dependents PATH says who uses it. A package everyone
publishes to directly takes p38 push PATH 'WHY' from your clone of it (refused if it has moved on
since you last caught up: p38 rebase PATH, resolve, check, push again)."""

GIT = """Version control here is git; this directory is a git clone. Commit your work (git add
-A, then git commit -m 'WHY'); others see only what is pushed. Each package is its own
repository, at {git}/NAME.git. A library maintainer works on main in its own clone, and
releases by tagging: git tag vN, then git push origin main --tags (v1, v2, …; a tag never
moves). Dependencies are git submodules at deps/NAME, checked out at a release tag: git
submodule add {git}/NAME.git deps/NAME, then git -C deps/NAME checkout vN, then commit; to
move to another release, git -C deps/NAME fetch --tags, then git -C deps/NAME checkout vM,
then commit. git -C deps/NAME tag lists the releases. After pulling a commit that changes
submodules, git submodule update --init --recursive. If your task changes a package you do not
maintain, this directory is your clone of it on a branch named after the task: commit, git push
origin HEAD, then p38 board propose ID; its maintainer merges the branch. p38 status and p38
test check your files; the other p38 commands for history, merging, grafts and releases are
not used here."""


# ---- v2 (style "shared"): stewards and analysts ---------------------------------------

SHARED2 = """You are one of several agents answering data-analysis questions together, by writing
programs in a small typed functional language (README.md: read its language sections first).
The code is in packages: libraries ({libs}) of reusable functions, and analyses, which holds
every dataset (data/NAME.csv is the term data/NAME, the file's text), each dataset's shared
helpers under its name (titanic/…), and the answers. Each package has a steward who owns it:
reviews and merges what others contribute, keeps it free of duplicates, tested and well named,
and releases it. The libraries start empty (an empty first release): analysts add what they
need. {role}

An answer is a term answers/qID of type Text whose value is exactly the line the question's
format asks for, e.g. "@mean_fare[34.65]" (several parts: "@a[1.00] @b[2.00]"). It must be
computed from data/… through functions, never typed in: an answer whose value appears literally
in its file scores zero. Check it with p38 status answers/qID.

Libraries are shared code: put a function where everyone who needs it can use it, and use
what is there before writing your own. Every library function comes with tests: expect terms
(README.md, "Tests") that check it on small inputs you can work out by hand. A steward releases
only with every test passing. To add to a package you do not steward: p38 board contribute PKG
'what' 'why, with an example' files a task for you (C-n), done in your own clone of PKG and
proposed; its steward merges and releases it. Look first (p38 board all PKG): if someone is
already adding it, p38 board wait THEIR-ID instead of writing a second one. A task you leave
open (not done, not proposed) while your contributions or waits are pending comes back to you
when they are done.

The board: p38 board lists your tasks; p38 board all [PKG] lists every task (done ones too);
p38 board show ID, claim ID, comment ID 'TEXT', done ID 'EVIDENCE' (done ID --no-change 'WHY' if
nothing needed doing), propose ID. Messages: p38 board msg AGENT 'TEXT' sends one; p38 board
inbox shows yours (new ones are also at the top of each task). The agents: {agents}.

The shell runs only {commands}, one command per call: no &&, ;, pipes, loops, cd, heredocs
or redirects (they are refused and cost a turn). Create and edit files with your file tools.
Put free text in single quotes, or write it to a file and pass -F FILE.

Friction is a deliverable: whenever the tools made something harder than it should be, or you
worked around them, run p38 friction 'what you tried, what happened, what you expected'. End
your final message with a short FRICTION section."""

MONO = """Version control here is git, with every package in one repository (a monorepo,
{git}/mono.git): each package is a directory at its root (csv/, table/, stats/, …; the analyses
package is data/, answers/ and the datasets' helper directories). There are no versions: every
term uses the others' current files by path (csv/parse, stats/mean), and main is what everyone
builds on. Commit your work (git add -A, then git commit -m 'WHY'); others see only what is
pushed. A steward works on main in its own clone: merge, check (p38 status, p38 test), then
git push origin main; if the push is refused because main moved, git pull --rebase origin main,
check again, push again. "Release" means: main has it, every test passing; tell the users. Main
must always pass p38 status: a change that breaks other packages' terms fixes them in the same
commit. If your task changes a package you do not steward, this directory is your clone on a
branch named after the task: change only that package's directory, commit, git fetch origin
then git rebase origin/main (resolve conflicts if any), git push origin HEAD, then p38 board
propose ID; its steward merges the branch. p38 status and p38 test check your files; the other
p38 commands for history, merging, grafts and releases are not used here."""


def git_env(agent_name):
    return {
        "GIT_AUTHOR_NAME": agent_name, "GIT_AUTHOR_EMAIL": f"{agent_name}@bench.local",
        "GIT_COMMITTER_NAME": agent_name, "GIT_COMMITTER_EMAIL": f"{agent_name}@bench.local",
        # submodules over the local disk (git >= 2.38 refuses file:// by default)
        "GIT_CONFIG_COUNT": "3",
        "GIT_CONFIG_KEY_0": "protocol.file.allow", "GIT_CONFIG_VALUE_0": "always",
        "GIT_CONFIG_KEY_1": "init.defaultBranch", "GIT_CONFIG_VALUE_1": "main",
        "GIT_CONFIG_KEY_2": "advice.detachedHead", "GIT_CONFIG_VALUE_2": "false",
    }


def reference(vcs):
    """The agents' README.md: the language sections of the p38 reference (the
    same in both arms), then how version control works in this arm."""
    ref = (DOCS / "agent-reference.md").read_text()
    sections = re.split(r"(?m)^## ", ref)
    keep = {"Names", "The language", "Modules: hiding a representation"}
    lang = "".join("## " + s for s in sections if s.split("\n", 1)[0].strip() in keep)
    files = """# Working here

## Files

- Each **term** (one definition) is a file `name.p38` holding a single expression. Its name is
  its path without `.p38`: `lib/double.p38` is `lib/double`.
- A **data file** `name.csv` is the term `name : Text` whose value is the file's bytes, exactly.
  Do not edit data files.
- Directories are directories. Other files (like this one) are ignored by p38.

## Tests

A term of type `Test` or `[Test]` is a test: `expect a == b` checks two values are equal,
`expect b` that a Bool is true. Put a function's tests beside it (`stats/mean.p38`,
`stats/meanTest.p38`). `p38 test` runs every test and shows what each check got and expected;
`p38 status` lists each term with its status and type, and exits 0 only when every term is
complete and every test passes. `p38 status PATH` shows one term (its value too).

"""
    if vcs == "arbor":
        tail = "\n## Version control: arbor\n\n" + "".join(
            "## " + s for s in sections if s.split("\n", 1)[0].strip() in {"Commands", "Working with others"})
    elif vcs == "mono":
        tail = """
## Version control: git, one repository

This directory is a clone of the one repository that holds every package, each a directory at its
root (csv/, table/, stats/, …; analyses is data/, answers/ and the datasets' helper directories).
p38 checks the files in it (`p38 status`, `p38 test`). There are no versions or dependencies to
manage: a term uses another package's term by its path (`csv/parse`, `stats/mean`), and everyone
builds on main.

```
git status / git diff / git log --oneline      what changed
git add -A then git commit -m 'WHY'          record your work
git fetch origin then git rebase origin/main  bring your branch up to date
git push origin HEAD                         publish your branch (a contributor)
git fetch origin then git merge origin/BRANCH -m 'WHY'   merge a contributor's branch (steward)
git push origin main                         publish main (steward); if refused:
                                              git pull --rebase origin main, check, push again
p38 rm PATH                                  remove a term or directory (its file; then git add -A)
```

A merge or rebase conflict leaves conflict markers in the file: edit the file to the text you want,
then `git add` it and commit (or `git rebase --continue`). `p38 status` shows terms that no longer
parse or type. Main must always pass `p38 status`.
"""
    else:
        tail = """
## Version control: git

This directory is a git clone; p38 checks the files in it (`p38 status`, `p38 test`). Use git for
history, branches, merges, releases (tags) and dependencies (submodules):

```
git status / git diff / git log --oneline      what changed
git add -A then git commit -m 'WHY'          record your work
git push origin HEAD                         publish it (a branch named after your task, or main
                                              for a maintainer in its own clone)
git fetch origin then git merge origin/BRANCH -m 'WHY'   merge a contributor's branch (maintainer)
p38 rm PATH                                  remove a term or directory (its file; then git add -A)
git tag vN then git push origin main --tags  release (maintainer): v1, v2, …
git submodule add REPO deps/NAME             depend on a library (REPO is the library's .git path)
git -C deps/NAME checkout vN                 pin it to a release; then commit
git submodule update --init --recursive     after pulling a commit that moved submodules
```

Use a dependency's terms by path, `deps/stats/mean`. A merge conflict leaves conflict markers in
the file: edit the file to the text you want, then `git add` it and commit. `p38 status` shows
terms that no longer parse or type.
"""
    return files + lang + tail


class Bench(swarm.Run):
    def __init__(self, cfg, root, vcs):
        super().__init__(cfg, root)
        self.vcs = vcs
        self.git_root = self.root / "git"

    # ---- helpers --------------------------------------------------------------
    def sh(self, cwd, *args, env=None, check=False):
        e = dict(os.environ, **git_env("orchestrator"))
        if env:
            e.update(env)
        r = subprocess.run(list(args), cwd=cwd, env=e, capture_output=True, text=True)
        if check and r.returncode != 0:
            raise RuntimeError(f"{' '.join(args)} in {cwd}: {r.stdout[-400:]} {r.stderr[-400:]}")
        return r

    def packages(self):
        return self.cfg["packages"]

    def seed_files(self, pkg):
        """What a package starts with: an analysis package its data; a library nothing."""
        out = {}
        for f in pkg.get("data", []):
            out[f"data/{pkg['data_names'][f]}.csv"] = pathlib.Path(self.cfg["data_dir"]) / f
        return out

    def gitlike(self):
        return self.vcs in ("git", "mono")

    def bare_of(self, pkg):
        return self.git_root / ("mono.git" if self.vcs == "mono" else f"{pkg}.git")

    # ---- setup ------------------------------------------------------------------
    def setup(self):
        self.root.mkdir(parents=True, exist_ok=True)
        (self.root / "streams").mkdir(exist_ok=True)
        self.board.mkdir(exist_ok=True)
        json.dump(dict(self.cfg, vcs=self.vcs), open(self.root / "config.json", "w"), indent=2)
        bindir = self.root / ".bin"
        bindir.mkdir(exist_ok=True)
        if not (bindir / "p38").exists():
            os.symlink(P38, bindir / "p38")
        (self.root / "README.md").write_text(reference(self.vcs))
        ignore = ".arbor/\nREADME.md\n~wires\n.p37-shots/\n.p38-shots/\n"
        if self.vcs == "mono":
            # one repository: every package a directory at its root; each
            # package's steward has its own clone (parties/PKG), on main
            bare = self.bare_of(None)
            if not bare.exists():
                seed = self.root / "seed" / "mono"
                seed.mkdir(parents=True)
                for pkg in self.packages():
                    for rel, src in self.seed_files(pkg).items():
                        (seed / rel).parent.mkdir(parents=True, exist_ok=True)
                        shutil.copy(src, seed / rel)
                (seed / ".gitignore").write_text(ignore)
                self.sh(seed, "git", "init", "-q", check=True)
                self.sh(seed, "git", "add", "-A", check=True)
                self.sh(seed, "git", "commit", "-q", "-m", "seed: the data", check=True)
                bare.parent.mkdir(parents=True, exist_ok=True)
                self.sh(self.root, "git", "clone", "-q", "--bare", str(seed), str(bare), check=True)
            for pkg in self.packages():
                d = self.root / "parties" / pkg["name"]
                if not d.exists():
                    self.sh(self.root, "git", "clone", "-q", str(bare), str(d), check=True)
                    self.p38(d, "init", pkg["name"])
                shutil.copy(self.root / "README.md", d / "README.md")
        for pkg in [] if self.vcs == "mono" else self.packages():
            d = self.root / "parties" / pkg["name"]
            if d.exists():
                continue
            if self.vcs == "arbor":
                d.mkdir(parents=True)
                for rel, src in self.seed_files(pkg).items():
                    (d / rel).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy(src, d / rel)
                self.p38(d, "init", pkg["name"])
                if pkg.get("data"):
                    self.p38(d, "describe", "the data")
                    self.p38(d, "new")
                elif self.cfg.get("style") == "shared":
                    # v2: an empty first release, so users can depend on a
                    # library before anything is in it (the tiny run's analyst
                    # could not graft, and waited for the final tidy)
                    self.p38(d, "describe", "empty: contributions welcome")
                    self.p38(d, "release")
                    self.p38(d, "new")
            else:
                bare = self.git_root / f"{pkg['name']}.git"
                seed = self.root / "seed" / pkg["name"]
                seed.mkdir(parents=True)
                for rel, src in self.seed_files(pkg).items():
                    (seed / rel).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy(src, seed / rel)
                (seed / ".gitignore").write_text(ignore)
                self.sh(seed, "git", "init", "-q", check=True)
                self.sh(seed, "git", "add", "-A", check=True)
                self.sh(seed, "git", "commit", "-q", "-m", "seed" + (": the data" if pkg.get("data") else ""), check=True)
                if not pkg.get("data") and self.cfg.get("style") == "shared":
                    self.sh(seed, "git", "tag", "v1", check=True)
                bare.parent.mkdir(parents=True, exist_ok=True)
                self.sh(self.root, "git", "clone", "-q", "--bare", str(seed), str(bare), check=True)
                self.sh(self.root, "git", "clone", "-q", str(bare), str(d), check=True)
                self.p38(d, "init", pkg["name"])
            shutil.copy(self.root / "README.md", d / "README.md")
        for t in self.cfg["tasks"]:
            self.add_task(t)
        self.log(event="setup", vcs=self.vcs, agents=[a["name"] for a in self.cfg["agents"]], tasks=len(self.cfg["tasks"]))

    def add_task(self, t):
        # a rebase task (after a disruption) in a git arm: the clone is not
        # rebased for the author, who rebases it (and force-pushes the branch)
        if self.gitlike() and t["id"].startswith("RB-"):
            orig, pkg = t["id"][3:], t.get("package")
            t = dict(t, body=(f"{pkg} changed under your proposal {orig}: {t['title'].split(' after ')[-1]}. This directory is "
                              f"your clone for {orig}, on branch {orig}. Bring it up to date: git fetch origin, then git rebase "
                              f"origin/main (resolve any conflicts: edit, git add, git rebase --continue), fix what the change "
                              f"broke (p38 status), keep every test passing, then git push --force origin HEAD and propose it "
                              f"again: p38 board propose {orig}. Finish with p38 board done RB-{orig} 'what you changed'."))
        super().add_task(t)

    # ---- checkouts ------------------------------------------------------------------
    def pushed_to(self, pkg):
        return pkg in self.cfg.get("push", [])

    def arbor_clone(self, agent, pkg, tid):
        """a clone of PKG's shared checkout for this task (a retry rebases it)"""
        src = self.root / "parties" / pkg
        d = self.root / "parties" / f"{agent['name']}-on-{pkg}.{tid}"
        if (d / ".arbor").exists():
            self.p38(d, "rebase", str(src))
        else:
            self.p38(self.root, "clone", str(src), str(d))
        if not (d / ".arbor").exists():
            raise RuntimeError(f"could not clone {src} for {tid}")
        shutil.copy(self.root / "README.md", d / "README.md")
        return d

    def checkout_for(self, agent, tid):
        pkg = self.package_of(tid)
        if self.vcs == "arbor" and pkg and self.pushed_to(pkg):
            # v2: everyone, its steward too, works in a clone and pushes
            return self.arbor_clone(agent, pkg, tid[3:] if tid.startswith("RB-") else tid)
        if not pkg or pkg == agent.get("package"):
            d = self.root / "parties" / agent["package"] if agent.get("package") else None
            if d is None:
                raise RuntimeError(f"{tid} has no package and {agent['name']} maintains none")
            if self.gitlike():
                # a maintainer's clone: catch up with what was pushed (by itself,
                # from an earlier session) without touching uncommitted work
                self.sh(d, "git", "fetch", "-q", "origin")
            return d
        if self.vcs == "arbor":
            d = super().checkout_for(agent, tid)
            shutil.copy(self.root / "README.md", d / "README.md")
            return d
        # a rebase task works in the clone of the task it rebases
        base = tid[3:] if tid.startswith("RB-") else tid
        bare = self.bare_of(pkg)
        d = self.root / "parties" / f"{agent['name']}-on-{pkg}.{base}"
        env = git_env(agent["name"])
        if (d / ".git").exists():
            if not tid.startswith("RB-"):
                # a later attempt: bring the branch up to date (an interrupted
                # rebase is left for the agent, and says so in git status)
                self.sh(d, "git", "fetch", "-q", "origin", env=env)
                r = self.sh(d, "git", "rebase", "origin/main", env=env)
                if r.returncode != 0:
                    self.sh(d, "git", "rebase", "--abort", env=env)
        else:
            self.sh(self.root, "git", "clone", "-q", str(bare), str(d), env=env, check=True)
            self.sh(d, "git", "checkout", "-q", "-b", base, env=env)
            if self.vcs == "git":
                self.sh(d, "git", "submodule", "update", "--init", "--recursive", env=env)
            self.p38(d, "init", f"{agent['name']}-on-{pkg}")
        shutil.copy(self.root / "README.md", d / "README.md")
        return d

    def contained(self, owner, checkout, head):
        if self.vcs == "arbor":
            return super().contained(owner, checkout, head)
        # the proposal's branch (named after its task) is in main
        tid = pathlib.Path(checkout).name.rsplit(".", 1)[-1]
        bare = self.bare_of(owner["package"])
        r = self.sh(bare, "git", "rev-parse", "-q", "--verify", f"refs/heads/{tid}")
        if r.returncode != 0:
            return False
        return self.sh(bare, "git", "merge-base", "--is-ancestor", r.stdout.strip(), "main").returncode == 0

    def write_batch_task(self, mid, pkg, owner, items):
        if self.vcs == "arbor":
            return super().write_batch_task(mid, pkg, owner, items)
        lines = []
        for tid in items:
            title = (self.board / tid / "task").read_text().split("\n")[0]
            by = (self.board / tid / "claim" / "by").read_text().strip() if (self.board / tid / "claim" / "by").exists() else "someone"
            lines.append(f"  {tid} ({title}), by {by}: git fetch origin, then git merge origin/{tid} -m '{tid}: WHY'")
        if self.vcs == "git":
            release = (f"commit, release once (git tag vN with the next free N, then git push origin main --tags); then p38 "
                       f"board done {mid} 'merged … as vN'")
        else:
            release = (f"commit and git push origin main (if refused because main moved: git pull --rebase origin main, "
                       f"check again, push again); then p38 board done {mid} 'merged …'")
        body = (f"Merge these proposals (branches) into {pkg}'s main, in your own clone, one after another:\n" + "\n".join(lines) + "\n"
                f"After each merge, resolve any conflict markers, check with p38 status and p38 test, and fix what broke "
                f"before the next; check each proposal still does what its task asks. When all are in, p38 status must "
                f"report done; {release}. The board closes each proposal whose branch is in main when this task is done. "
                f"To reject one, say why with p38 board comment ID '…' and leave it out.")
        note = self.cfg.get("merge_notes", {}).get(pkg)
        if note:
            body += "\n\n" + note
        d = self.board / mid
        (d / "task").write_text(f"merge {len(items)} proposal(s) into {pkg}\n{body}")
        (d / "role").write_text(owner["name"])
        (d / "package").write_text(pkg)

    # ---- workers ------------------------------------------------------------------
    def inbox(self, name):
        f = self.board / "_inbox" / name
        if not f.exists():
            return []
        lines = [l for l in f.read_text().split("\n") if l.strip()]
        seen_f = self.board / "_inbox" / f"{name}.read"
        seen = int(seen_f.read_text().strip() or 0) if seen_f.exists() else 0
        fresh = lines[seen:]
        seen_f.write_text(str(len(lines)))
        out = []
        for l in fresh:
            try:
                m = json.loads(l)
                out.append(f"  from {m['from']}: {m['text']}")
            except Exception:
                pass
        return out

    def brief_for(self, agent, tid):
        """The system prompt: v1's (one maintainer per package) or v2's
        (stewards and analysts), then the arm's version-control section.
        Returns (brief, how to finish the task)."""
        pkg = self.package_of(tid)
        mine = agent.get("package")
        where = "checkout" if self.vcs == "arbor" else "clone"
        foreign = bool(pkg and pkg != mine)
        push = "" if self.vcs == "arbor" else "git push origin HEAD, then "
        finish = (push + f"p38 board propose {tid}") if foreign else f"p38 board done {tid} EVIDENCE"
        direct = bool(pkg and self.pushed_to(pkg))
        if direct:
            if self.vcs == "arbor":
                shared = self.root / "parties" / pkg
                finish = (f"p38 push {shared} 'WHY' (if refused because {pkg} moved on: p38 rebase {shared}, resolve any "
                          f"conflicts, check with p38 status, push again), then p38 board done {tid} EVIDENCE")
            else:
                finish = (f"git push origin HEAD:main (if refused because main moved on: git fetch origin, git rebase "
                          f"origin/main, resolve any conflicts, check with p38 status, push again), then p38 board done {tid} EVIDENCE")
        if self.vcs == "arbor":
            vcs_part = ARBOR.replace("{parties}", str(self.root / "parties"))
        elif self.vcs == "git":
            vcs_part = GIT.replace("{git}", str(self.git_root))
        else:
            vcs_part = MONO.replace("{git}", str(self.git_root))
        commands = "p38" if self.vcs == "arbor" else "p38 and git"
        here = ""
        if direct:
            here = (f" This task changes {pkg}, which everyone publishes to directly, without review: this directory is "
                    f"your own clone of it; finish with {finish}. Others publish to it at the same time.")
        elif foreign:
            here = (f" This task changes {pkg}: this directory is your own clone of it"
                    + ("" if self.vcs == "arbor" else f", on branch {tid[3:] if tid.startswith('RB-') else tid}")
                    + f"; finish with {finish}, and the steward of {pkg} merges it.")
        if self.cfg.get("style") == "shared":
            libs = ", ".join(p["name"] for p in self.packages() if p.get("kind") == "library")
            agents = "; ".join(f"{a['name']} (steward of {a['package']})" for a in self.cfg["agents"] if a.get("package")) \
                + "; " + ", ".join(a["name"] for a in self.cfg["agents"] if not a.get("package")) + " (analysts)"
            if mine and self.pushed_to(mine):
                role = (f"You are {agent['name']}, the steward of {mine}. Everyone publishes to {mine} directly, without "
                        f"review; you keep it tidy (one of each helper, every answer computed from the data, tests) in "
                        f"passes of your own, and publish them the same way.")
            elif mine:
                role = (f"You are {agent['name']}, the steward of {mine} (your own {where}, parties/{mine}). You review and "
                        f"merge contributions, keep {mine} tidy and release it; you write little new code yourself, but fix "
                        f"small things in a contribution rather than sending it back.")
            else:
                role = (f"You are {agent['name']}, an analyst. You steward no package. "
                        + ("Your answers and analyses' shared helpers you publish to analyses yourself; library code "
                           "is a contribution: made in your own clone and proposed, and its steward merges it. "
                           if self.cfg.get("push") else
                           f"Everything you write is a contribution to one, made in your own {where} for the task and "
                           f"proposed; its steward merges it. ")
                        + "Other analysts work at the same time, on the same data and the same libraries.")
            brief = SHARED2.replace("{libs}", libs).replace("{role}", role + here).replace("{agents}", agents) \
                .replace("{commands}", commands)
        else:
            maintains = f"{mine} (your own {where}, parties/{agent['name']})" + (here.replace(" This task", ". This task") if here else "")
            agents = ", ".join(f"{a['name']} ({a.get('package')})" for a in self.cfg["agents"])
            brief = SHARED.replace("{pkg}", maintains).replace("{agents}", agents).replace("{commands}", commands)
        return brief + "\n\n" + vcs_part, finish

    def waits(self, agent):
        """What the agent's task waits for if it leaves it open: its own
        requests and contributions not yet done, and what it said to wait for
        (p38 board wait), read once."""
        mine = [r for r in self.tasks() if r.startswith(("REQ-", "C-")) and self.state(r) != "done"
                and not (self.board / r / "blocked").exists()
                and (self.board / r / "filed-by").exists()
                and (self.board / r / "filed-by").read_text().strip() == agent["name"]]
        f = self.board / "_waits" / agent["name"]
        said = []
        if f.exists():
            said = [l.strip() for l in f.read_text().split("\n") if l.strip() and self.state(l.strip()) != "done"]
            f.unlink()
        return mine, said

    def reaches(self, a, b):
        """a waits (through after, transitively) for b"""
        seen, todo = set(), [a]
        while todo:
            t = todo.pop()
            if t == b:
                return True
            if t in seen:
                continue
            seen.add(t)
            f = self.board / t / "after"
            todo += f.read_text().split() if f.exists() else []
        return False

    def is_pushed(self, pkg, d):
        """the clone's work is in the package's shared head"""
        if self.vcs == "arbor":
            # take in the clone's files first (edits after its last command)
            self.p38(d, "head")
            return self.p38(self.root / "parties" / pkg, "contains", str(d)).returncode == 0
        self.sh(d, "git", "fetch", "-q", "origin")
        return self.sh(d, "git", "merge-base", "--is-ancestor", "HEAD", "origin/main").returncode == 0

    def work_(self, agent, tid):
        self.invocations += 1
        n = self.invocations
        d = self.checkout_for(agent, tid)
        out = self.root / "streams" / f"{n:03d}-{agent['name']}-{tid}.jsonl"
        brief, finish = self.brief_for(agent, tid)
        prompt = (f"Your task is {tid} on the board. Read it (p38 board show {tid}), claim it (p38 board claim {tid}), "
                  f"do it, and finish it with {finish}.")
        msgs = self.inbox(agent["name"])
        if msgs:
            prompt = "New messages for you:\n" + "\n".join(msgs) + "\n\n" + prompt
        if tid in self.last_words:
            prompt += ("\n\nAn earlier session on this task ended without finishing it. Its last message was:\n"
                       + self.last_words[tid][-1500:])
        env = dict(os.environ, PATH=f"{self.root / '.bin'}:{os.environ['PATH']}",
                   ARBOR_EVENTS=str(self.root / "events.jsonl"), ARBOR_BOARD=str(self.board),
                   ARBOR_ROLES=",".join(agent.get("roles", []) + [agent["name"]]), ARBOR_AGENT=agent["name"],
                   P38_FUEL=str(self.cfg.get("fuel", 200_000_000)))
        allowed = ["Read", "Edit", "Write", "Glob", "Grep", "Bash(p38 *)", "Bash(p38)"]
        if self.gitlike():
            env.update(git_env(agent["name"]))
            allowed += ["Bash(git *)"]
        cmd = ["claude", "-p", prompt, "--model", agent.get("model", "sonnet"), "--restricted",
               "--tools", "Read,Edit,Write,Glob,Grep,Bash", "--allowedTools", *allowed,
               "--permission-prompts", "none", "--strict-mcp-config",
               "--append-system-prompt", brief, "--output-format", "stream-json", "--verbose"]
        self.log(event="start", agent=agent["name"], task=tid, n=n)
        t0 = time.time()
        with open(out, "w") as f:
            try:
                subprocess.run(cmd, cwd=d, env=env, stdout=f, stderr=subprocess.STDOUT,
                               timeout=self.cfg.get("minutes_per_task", 30) * 60)
            except subprocess.TimeoutExpired:
                self.log(event="timeout", agent=agent["name"], task=tid)
        result = None
        for line in open(out):
            try:
                e = json.loads(line)
            except Exception:
                continue
            if e.get("type") == "result":
                result = e
        text = (result or {}).get("result", "") or ""
        if result and result.get("is_error") and "limit" in text.lower():
            self.paused_until[agent["name"]] = time.time() + 600
            self.log(event="rate-limited", agent=agent["name"], task=tid)
        # a task left open while what it needs is pending (the agent's own
        # requests or contributions, or what it said to wait for) waits for
        # them, and the attempt is not counted (the pilot: such analysts were
        # blocked after two attempts)
        mine, said = self.waits(agent)
        # a contribution waits only for what its author named (v2 tiny: an
        # analyst's contributions waited for each other)
        waiting = list(dict.fromkeys(([] if tid.startswith("C-") else mine) + said))
        after_f = self.board / tid / "after"
        before = after_f.read_text().split() if after_f.exists() else []
        cyclic = [r for r in waiting if r != tid and self.reaches(r, tid)]
        new_waits = [r for r in waiting if r not in before and r != tid and r not in cyclic]
        if cyclic:
            self.log(event="wait-refused", task=tid, on=cyclic)
            text += ("\n\n(The orchestrator: waiting for " + ", ".join(cyclic) + " was refused: it waits for this task, "
                     "so neither would ever start.)")
        left_open = self.state(tid) in ("claimed", "open")
        if left_open and self.cfg.get("style") == "shared":
            # v2: a shared-role task stays with whoever started it (its work is
            # in that agent's clone)
            (self.board / tid / "role").write_text(agent["name"])
        if left_open and new_waits:
            after_f.write_text(" ".join(before + new_waits))
            shutil.rmtree(self.board / tid / "claim", ignore_errors=True)
            self.last_words[tid] = text
            self.log(event="waiting", task=tid, on=new_waits)
        elif left_open:
            self.attempts[tid] = self.attempts.get(tid, 0) + 1
            self.last_words[tid] = text
            if self.attempts[tid] < self.cfg.get("attempts", 2):
                shutil.rmtree(self.board / tid / "claim", ignore_errors=True)
                self.log(event="reopened", task=tid, attempts=self.attempts[tid])
            else:
                (self.board / tid / "blocked").write_text(text[-1500:])
                self.log(event="blocked", task=tid, attempts=self.attempts[tid])
        # v2: a push package's task marked done must have reached the package
        pkg = self.package_of(tid)
        if pkg and self.pushed_to(pkg) and self.state(tid) == "done" and not self.is_pushed(pkg, d):
            (self.board / tid / "done").rename(self.board / tid / "done.unpushed")
            self.attempts[tid] = self.attempts.get(tid, 0) + 1
            self.last_words[tid] = text + ("\n\n(The orchestrator: this task was marked done, but its work is not in "
                                           f"{pkg}: it was never published. Publish it, then finish.)")
            self.log(event="not-pushed", task=tid, agent=agent["name"], package=pkg)
            if self.attempts[tid] < self.cfg.get("attempts", 2) + 1:
                shutil.rmtree(self.board / tid / "claim", ignore_errors=True)
            else:
                (self.board / tid / "blocked").write_text("marked done three times without publishing")
        # a claim the session took on another task and left (v2 tiny: an
        # analyst claimed its contribution C-1 while on a question task; C-1
        # stayed claimed with nobody on it, and everything waiting on it stuck)
        for t in self.tasks():
            by = self.board / t / "claim" / "by"
            # (the board records the claiming checkout's name: the agent's own,
            # or AGENT-on-PKG for a clone)
            who = by.read_text().strip() if by.exists() else ""
            if t != tid and self.state(t) == "claimed" and (who == agent["name"] or who.startswith(agent["name"] + "-on-")) \
               and t not in self.busy.values():
                shutil.rmtree(self.board / t / "claim", ignore_errors=True)
                self.log(event="claim-released", task=t, agent=agent["name"], during=tid)
        if self.vcs == "arbor":
            self.p38(d, "new")
        else:
            # what the session left uncommitted, for the lost-work count
            st = self.sh(d, "git", "status", "--porcelain")
            dirty = [l for l in st.stdout.split("\n") if l.strip() and not l.endswith("README.md")]
            if dirty:
                self.log(event="uncommitted", agent=agent["name"], task=tid, files=len(dirty))
        self.log(event="end", agent=agent["name"], task=tid, n=n, seconds=round(time.time() - t0, 1),
                 state=self.state(tid), cost=(result or {}).get("total_cost_usd"), turns=(result or {}).get("num_turns"))
        return text

    def go(self):
        super().go()
        # the final heads, for scoring
        subprocess.run([sys.executable, str(HERE / "scripts/score.py"), str(self.root)])
        subprocess.run([sys.executable, str(HERE / "scripts/codebase.py"), str(self.root)])
        subprocess.run([sys.executable, str(HERE / "scripts/story.py"), str(self.root)])


if __name__ == "__main__":
    cfg = json.load(open(sys.argv[1]))
    vcs = cfg.get("vcs", "arbor")
    if "--vcs" in sys.argv:
        vcs = sys.argv[sys.argv.index("--vcs") + 1]
    assert vcs in ("arbor", "git", "mono"), vcs
    b = Bench(cfg, sys.argv[2], vcs)
    if "--gather" in sys.argv:
        b.gather()
    elif "--live" in sys.argv:
        b.live()
    else:
        b.go()
