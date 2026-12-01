"""p38: an InfiAgent-DABench workload for scripts/bench.py.

    python3 runs/make_dabench.py [pilot|tiny|full] > runs/dabench-SIZE.json

Libraries (maintained by library agents; nothing seeded: they design them):
    csv     reading tables: quoting, header, columns as text and as numbers
    table   working with a table: columns, filters, group-by, derived columns
    stats   descriptive statistics, correlation, distributions and tests, outliers
    (full:) ml   regression and simple classifiers

One analysis package per dataset, maintained by its analyst, holding its data
and answering its questions. Tasks:

    PKG-plan        analyst: read the questions and the data; ask the libraries
                    for what is general (p38 board request); comment a plan
    K-LIB-plan      library maintainer, after every analyst's plan: design the
                    library from the requests, build a first slice with tests,
                    release
    PKG-qA-B        analyst, after its plan and every library's plan: answer a
                    few questions (three at a time), using and growing the libraries
    K-LIB-tidy      after every answer task: duplicates out, every function
                    tested, release
    PKG-final       after every tidy: move to the latest releases, every answer
                    still right, published

REQ-n (requests) and M- (merges) appear during the run.
"""
import json
import os
import re
import sys

DABENCH = os.environ.get("DABENCH", os.path.expanduser("~/Projects/InfiAgent/examples/DA-Agent/data"))
QUESTIONS = os.path.join(DABENCH, "da-dev-questions.jsonl")
LABELS = os.path.join(DABENCH, "da-dev-labels.jsonl")
TABLES = os.path.join(DABENCH, "da-dev-tables")

LIBS = {
    "csv": "reading tables from CSV text: quoting, the header, columns as text and as numbers, missing values",
    "table": "working with a table: selecting columns and rows, filtering, sorting, group-by, derived columns",
    "stats": "statistics on numbers: mean, median, standard deviation, quantiles, correlation, distributions "
             "and tests (skew, kurtosis, normality, chi-square, t-test), z-scores and outliers",
    "ml": "simple models: linear regression, logistic regression, k-means, train/test splits, accuracy",
}

SIZES = {
    # 4 questions on one dataset, two libraries: for checking the harness
    "tiny": {"datasets": {"insurance": ["insurance.csv"]}, "libs": ["csv", "stats"], "limit": 4},
    "pilot": {"datasets": {"titanic": ["titanic.csv"], "titanicTrain": ["titanic_train.csv"],
                           "autoMpg": ["auto-mpg.csv"], "insurance": ["insurance.csv"]},
              "libs": ["csv", "table", "stats"], "limit": None},
    "full": None,  # every file: one package per file, ml added
}


def term_name(f):
    """a data file's term name: letters and digits, camel-cased, starting with a letter"""
    parts = [p for p in re.split(r"[^A-Za-z0-9]+", os.path.splitext(f)[0]) if p]
    s = parts[0].lower() + "".join(p[:1].upper() + p[1:] for p in parts[1:]) if parts else "data"
    return s if s[0].isalpha() else "t" + s


def main():
    size = sys.argv[1] if len(sys.argv) > 1 else "pilot"
    qs = [json.loads(l) for l in open(QUESTIONS)]
    if SIZES[size] is None:
        files = sorted({q["file_name"] for q in qs})
        datasets = {term_name(f): [f] for f in files}
        libs, limit = list(LIBS), None
    else:
        datasets, libs, limit = SIZES[size]["datasets"], SIZES[size]["libs"], SIZES[size]["limit"]

    packages, agents, tasks = [], [], []
    for lib in libs:
        packages.append({"name": lib, "kind": "library", "purpose": LIBS[lib]})
        agents.append({"name": lib, "roles": [lib], "package": lib, "model": "opus"})
    plans = [f"{p}-plan" for p in datasets]
    chunks_all = []
    for pkg, files in datasets.items():
        mine = [q for q in qs if q["file_name"] in files][:limit]
        names = {f: term_name(f) for f in files}
        packages.append({"name": pkg, "kind": "analysis", "data": files, "data_names": names,
                         "questions": [q["id"] for q in mine]})
        agents.append({"name": pkg, "roles": [pkg], "package": pkg, "model": "sonnet"})

        def show(q):
            return (f"q{q['id']} ({q['level']}; {', '.join(q['concepts'])}; data/{names[q['file_name']]})\n"
                    f"  Question: {q['question']}\n  Constraints: {q['constraints']}\n  Format: {q['format']}")
        listing = "\n\n".join(show(q) for q in mine)
        libs_line = "; ".join(f"{l}: {LIBS[l]}" for l in libs)
        tasks.append({"id": f"{pkg}-plan", "role": pkg, "package": pkg, "title": f"{pkg}: read the questions and plan",
                      "body": (f"You will answer these questions about {', '.join('data/' + n for n in names.values())} "
                               f"(p38 status data/NAME shows the start of a table):\n\n{listing}\n\n"
                               f"Before writing answers: work out what each needs. Ask the library maintainers for what is "
                               f"general, one request per function or small group (p38 board request LIB 'what' 'why, with an "
                               f"example input and output'). The libraries: {libs_line}. They are empty now; their "
                               f"maintainers design them from what you all ask. Keep only what is specific to these "
                               f"questions for your own package. Finish with p38 board done {pkg}-plan and your plan: which "
                               f"question uses which library function.")})
        for i in range(0, len(mine), 3):
            chunk = mine[i:i + 3]
            tid = f"{pkg}-q{chunk[0]['id']}" + (f"-{chunk[-1]['id']}" if len(chunk) > 1 else "")
            chunks_all.append(tid)
            tasks.append({"id": tid, "role": pkg, "package": pkg,
                          "title": f"{pkg}: answer " + ", ".join(f"q{q['id']}" for q in chunk),
                          "after": [f"{pkg}-plan"] + [f"K-{l}-plan" for l in libs],
                          "body": ("Answer these questions, each as a term answers/qID of type Text whose value is the "
                                   "line its Format asks for, computed from the data:\n\n"
                                   + "\n\n".join(show(q) for q in chunk)
                                   + "\n\nUse the libraries' latest releases (depend on them; see your brief). When a "
                                     "library lacks a general function, ask its maintainer (p38 board request) or add it "
                                     "there yourself with tests and propose it; meanwhile answer the other questions. If you "
                                     "must wait for a request, answer what you can and end your session leaving the task "
                                     "open: it comes back to you when your requests are done. "
                                     "Follow each question's constraints exactly (rounding, which rows, which method). Where a "
                                     "constraint names a Python function (pandas, numpy, scipy, sklearn), compute what that "
                                     "function computes with its defaults: pandas' std, var, skew and kurt are sample "
                                     "statistics (n - 1, bias-corrected), numpy's std is the population one, scipy.stats "
                                     "functions as documented. "
                                     f"Finish with p38 board done {tid} and each answer's value (p38 status answers/qID).")})
    # the libraries cannot see the analysts' packages: the first lines of
    # each dataset (the tiny runs: csv's maintainer could not check quoting)
    peek = []
    for pkg, files in datasets.items():
        for f in files:
            with open(os.path.join(TABLES, f), errors="replace") as fh:
                head = "".join(fh.readline() for _ in range(4))
            peek.append(f"data/{term_name(f)} (in {pkg}), its first lines:\n" + "\n".join("  " + l[:300] for l in head.rstrip("\n").split("\n")))
    peek = "\n\n".join(peek)
    for lib in libs:
        tasks.append({"id": f"K-{lib}-plan", "role": lib, "package": lib, "title": f"{lib}: design the library from the requests",
                      "after": plans,
                      "body": (f"You maintain {lib}: {LIBS[lib]}. The analysts have read their questions and asked for "
                               f"what they need: the REQ- tasks for {lib} on the board (p38 board), and the plans on "
                               f"their -plan tasks. Design {lib}'s first API from them: names, types, which functions "
                               f"belong together, what other libraries it builds on (depend on their releases rather "
                               f"than copying). Build the functions most requests need, each with tests, and release. "
                               f"Close the requests you covered (p38 board done REQ-n 'what to use') and tell each asker "
                               f"what to use (p38 board msg AGENT '…'); leave the rest open for later. Finish with "
                               f"p38 board done K-{lib}-plan, the API and the release.\n\nThe datasets, for reference (they live in "
                               f"the analysts' packages, which you cannot open):\n\n{peek}")})
        tasks.append({"id": f"K-{lib}-tidy", "role": lib, "package": lib, "title": f"{lib}: tidy and release",
                      "after": chunks_all,
                      "body": (f"The answers are written. Make {lib} something others can rely on: no two functions "
                               f"doing the same thing (keep one, move its users), every exported function tested "
                               f"(p38 status shows which tests use each), names that say what they do, every open "
                               f"request for {lib} answered or closed with a reason. Release. Tell the analysts what "
                               f"changed (p38 board msg). Finish with p38 board done K-{lib}-tidy and the release.")})
    for pkg in datasets:
        tasks.append({"id": f"{pkg}-final", "role": pkg, "package": pkg, "title": f"{pkg}: final answers",
                      "after": [f"K-{l}-tidy" for l in libs],
                      "body": ("The libraries have their final releases. Move your package to them, check every "
                               "answers/qID still has the value its question's format asks for (p38 status), fix what "
                               "the new releases changed, make sure your own helpers are tested, and publish your "
                               "package's final state (see your brief: it is what gets scored). Finish with "
                               f"p38 board done {pkg}-final and a table of question, value, and how sure you are.")})

    cfg = {"name": f"InfiAgent-DABench ({size})", "vcs": "arbor",
           "data_dir": TABLES, "labels": LABELS, "questions_file": QUESTIONS,
           "packages": packages, "agents": agents, "tasks": tasks,
           "minutes": 360, "minutes_per_task": 30, "attempts": 2, "max_parallel": len(agents),
           "batch_cap": 4, "meta_model": "opus", "meta_every": 0, "meta": False, "fuel": 200_000_000,
           "phases": [{"name": f"dabench {size}", "tasks": None}]}
    print(json.dumps(cfg, indent=1, ensure_ascii=False))
    print(f"{size}: {len(packages)} packages, {len(agents)} agents, {len(tasks)} tasks, "
          f"{sum(len(p.get('questions', [])) for p in packages)} questions", file=sys.stderr)


if __name__ == "__main__":
    main()
