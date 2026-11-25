/* p35: the first parent of a root commit (what "the commit before" is for
   reuse counts), outside the web layer */
let parent = (st: Store.t, root: Hash.t): option(Hash.t) =>
  switch (Store.get_causal(st, root)) {
  | Some(Causal.Commit({parents: [p, ..._], _})) => Some(p)
  | _ => None
  };
