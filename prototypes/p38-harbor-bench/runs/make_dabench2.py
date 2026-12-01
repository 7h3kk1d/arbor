"""p38 v2: InfiAgent-DABench with shared editing, for scripts/bench.py.

    python3 runs/make_dabench2.py [tiny|pilot|full] > runs/dabench2-SIZE.json

v1 (make_dabench.py) gave each package one writer: analysts asked libraries for
functions and owned their dataset's package, so nothing was ever merged and
version control was hardly exercised (the pilot: a tie, 0 merges). v2 makes
several agents edit the same packages:

  stewards   one per package (csv, table, stats, ml in full, and analyses),
             opus. They own the package: review and merge contributions (the
             M- tasks), keep it free of duplicates, tested and well named,
             release. They write little new code themselves.
  analysts   analyst-1 … analyst-N, sonnet, one shared role. Not tied to a
             dataset: each question task holds a few questions on one concept
             across datasets (correlation on titanic, autoMpg and insurance),
             so analysts meet in the same data and the same library code.
             Answers (and analyses' shared helpers) they publish to the
             analyses package themselves, with no review (p38 push / git push
             to main; refused when someone published first: rebase, push
             again). A library function is a contribution (p38 board
             contribute LIB …, a C-n task for themselves, proposed and merged
             by the library's steward). Nothing is requested for others to
             write.

One analysis package, analyses, holds every dataset (data/NAME) and every
answer (answers/qID), so analysts' proposals to it meet there too.

Tasks:
    Q-CONCEPT-n     analyst: answer three questions (C-n and M- appear as they go)
    K-PKG-tidy-1    steward, after half the question tasks: duplicates out,
                    tests, names; release; tell the users what changed
    D-stats         (disruption, after a third of the question tasks) stats'
                    steward reworks the API: a breaking release
    K-PKG-tidy-2    steward, after every question task
    analyses-final  analyses' steward, after every tidy: the final releases,
                    every answer checked
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_dabench import LIBS, QUESTIONS, TABLES, LABELS, SIZES, term_name  # noqa: E402

ANALYSTS = {"tiny": 2, "pilot": 4, "full": 12}


def main():
    size = sys.argv[1] if len(sys.argv) > 1 else "pilot"
    qs = [json.loads(l) for l in open(QUESTIONS)]
    if SIZES[size] is None:
        files = sorted({q["file_name"] for q in qs})
        libs, limit = list(LIBS), None
    else:
        files = [f for fs in SIZES[size]["datasets"].values() for f in fs]
        libs, limit = SIZES[size]["libs"], SIZES[size]["limit"]
    names = {f: term_name(f) for f in files}
    mine = [q for q in qs if q["file_name"] in files]
    if limit:
        mine = mine[:limit]

    packages = [{"name": l, "kind": "library", "purpose": LIBS[l]} for l in libs]
    packages.append({"name": "analyses", "kind": "analysis", "data": files, "data_names": names,
                     "questions": [q["id"] for q in mine]})
    agents = [{"name": l, "roles": [l], "package": l, "model": "opus", "kind": "steward"} for l in libs]
    agents.append({"name": "analyses", "roles": ["analyses"], "package": "analyses", "model": "opus", "kind": "steward"})
    n_analysts = ANALYSTS[size]
    agents += [{"name": f"analyst-{i}", "roles": ["analyst"], "package": None, "model": "sonnet", "kind": "analyst"}
               for i in range(1, n_analysts + 1)]

    # questions grouped by their first concept, three at a time, datasets mixed;
    # the groups interleaved so concurrent analysts start on different concepts
    by_concept = {}
    for q in mine:
        by_concept.setdefault(q["concepts"][0], []).append(q)
    groups = {}
    for c, lst in by_concept.items():
        lst = sorted(lst, key=lambda q: (q["file_name"], q["id"]))
        # alternate datasets within a concept so a chunk spans several
        rr, seen = [], {}
        for q in lst:
            seen.setdefault(q["file_name"], []).append(q)
        while any(seen.values()):
            for f in list(seen):
                if seen[f]:
                    rr.append(seen[f].pop(0))
        groups[c] = [rr[i:i + 3] for i in range(0, len(rr), 3)]
    order = []
    while any(groups.values()):
        for c in sorted(groups):
            if groups[c]:
                order.append((c, groups[c].pop(0)))

    def slug(c):
        return "".join(w[:1].upper() + w[1:] for w in c.replace("-", " ").split())

    def show(q):
        return (f"q{q['id']} ({q['level']}; {', '.join(q['concepts'])}; data/{names[q['file_name']]})\n"
                f"  Question: {q['question']}\n  Constraints: {q['constraints']}\n  Format: {q['format']}")

    libs_line = "; ".join(f"{l}: {LIBS[l]}" for l in libs)
    tasks, qtasks, count = [], [], {}
    for c, chunk in order:
        count[c] = count.get(c, 0) + 1
        tid = f"Q-{slug(c)}-{count[c]}"
        qtasks.append(tid)
        tasks.append({"id": tid, "role": "analyst", "package": "analyses",
                      "title": f"answer {', '.join('q' + str(q['id']) for q in chunk)} ({c})",
                      "body": ("Answer these questions, each as a term answers/qID of type Text whose value is the line its "
                               "Format asks for, computed from the data:\n\n" + "\n\n".join(show(q) for q in chunk)
                               + f"\n\nThe libraries: {libs_line}. Use what they have (their latest releases); look before "
                                 "writing anything (p38 board all LIB shows what is being added). What is general belongs in a "
                                 "library, not here: add it there yourself with p38 board contribute LIB 'what' 'why, with an "
                                 "example' (a task for you, in a clone of LIB; its steward merges and releases it). Leave this "
                                 "task open while what it needs is being merged: end the session without finishing it and it "
                                 "comes back to you when your contributions (and any task you p38 board wait for) are done. What "
                                 "is specific to one dataset (its loaded table, a derived column) goes in this package under the "
                                 "dataset's name (titanic/…), shared by everyone answering about it: use it if it is there.\n\n"
                                 "Follow each question's constraints exactly (rounding, which rows, which method). Where a "
                                 "constraint names a Python function (pandas, numpy, scipy, sklearn), compute what that function "
                                 "computes with its defaults: pandas' std, var, skew and kurt are sample statistics (n - 1, "
                                 "bias-corrected), numpy's std is the population one, scipy.stats functions as documented. "
                                 f"Publish your work to analyses (your brief says how) and finish with p38 board done {tid} "
                                 f"and each answer's value.")})

    half = qtasks[: max(1, len(qtasks) // 2)]
    third = qtasks[max(0, len(qtasks) // 3 - 1)]
    stewards = libs + ["analyses"]
    for p in stewards:
        what = ("the shared helpers of the analyses package (each dataset's loaded table and derived columns, under "
                "the dataset's name): one of each, used by every answer that needs it; answers computed from the data, "
                "never typed in; every helper tested" if p == "analyses" else
                f"{p}: no two functions doing the same thing (keep one, move its users), every exported function tested "
                f"directly, names that say what they do, every open contribution for {p} merged or answered")
        for k, after in ((1, half), (2, qtasks)):
            tasks.append({"id": f"K-{p}-tidy-{k}", "role": p, "package": p, "title": f"{p}: tidy and release ({k} of 2)",
                          "after": after,
                          "body": (f"You steward {p}. Contributors have been adding to it. Make it something others can rely "
                                   f"on: {what}. p38 status shows which tests use each term. Release, and tell whoever uses "
                                   f"what changed (p38 board msg AGENT '…'). Finish with p38 board done K-{p}-tidy-{k} and "
                                   f"what you changed.")})
    tasks.append({"id": "analyses-final", "role": "analyses", "package": "analyses", "title": "analyses: final answers",
                  "after": [f"K-{p}-tidy-2" for p in stewards],
                  "body": ("The libraries have their final releases. Move analyses to them, check every answers/qID still has "
                           "the value its question's format asks for (p38 status), fix what the new releases changed, and "
                           "publish analyses' final state (see your brief: it is what gets scored). Finish with p38 board done "
                           "analyses-final and a table of question, value, and how sure you are.")})

    disruptions = []
    if "stats" in libs and len(qtasks) >= 3:
        disruptions.append({"id": "D-stats", "when_done": third, "task": {
            "id": "D-stats", "role": "stats", "package": "stats", "title": "stats: rework the API (a breaking release)",
            "body": ("Look at stats as a whole, as its users now see it, and make it consistent even where that breaks "
                     "them: one naming scheme; one shape for every test's result (a record such as {statistic, pvalue}); "
                     "near-duplicates merged into one function; arguments in one order. Do not keep the old names beside "
                     "the new ones. Every test passing, release, then tell every analyst what changed and how to move "
                     "(p38 board msg AGENT '…', one message each). Finish with p38 board done D-stats and the list of "
                     "changes.")}})

    notes = {p: ("Review each proposal as the package's steward: every new function has tests that check it on small "
                 "inputs worked out by hand; it does not duplicate one already here (if it does, keep one, make the "
                 "proposal use it, and tell its author); its name and types fit the package. Fix small things yourself "
                 "rather than rejecting.") for p in libs}
    notes["analyses"] = ("Review each proposal as analyses' steward: every answer is computed from data/… through functions, "
                         "never typed in; a dataset's helpers exist once, under its name, and every answer uses them (merge "
                         "duplicates); its dependencies are on the libraries' latest releases.")

    cfg = {"name": f"InfiAgent-DABench v2, shared editing ({size})", "vcs": "arbor", "style": "shared",
           "data_dir": TABLES, "labels": LABELS, "questions_file": QUESTIONS,
           "packages": packages, "agents": agents, "tasks": tasks, "disruptions": disruptions, "merge_notes": notes,
           "push": ["analyses"],
           "minutes": 480, "minutes_per_task": 30, "attempts": 2, "max_parallel": len(agents),
           "batch_cap": 4, "meta_model": "opus", "meta_every": 0, "meta": False, "fuel": 200_000_000,
           "phases": [{"name": f"dabench v2 {size}", "tasks": None}]}
    print(json.dumps(cfg, indent=1, ensure_ascii=False))
    print(f"{size}: {len(packages)} packages, {len(agents)} agents ({n_analysts} analysts), {len(qtasks)} question tasks, "
          f"{len(tasks)} tasks, {len(mine)} questions, disruption after {third}", file=sys.stderr)


if __name__ == "__main__":
    main()
