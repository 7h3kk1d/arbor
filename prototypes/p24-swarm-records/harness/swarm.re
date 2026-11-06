/* A scripted swarm over one store.
 *
 * Three producer agents each own a library namespace with a function open in
 * `step`, and each means something different by `step`:
 *
 *   A  lib  inc   = \x. x + step      step is a number to add
 *   B  sim  tick  = \s. step s        step is a state transition
 *   C  geo  scale = \x. x * step      step is a factor
 *
 * Two consumer agents, D and E, share namespace `app` and use all three. They
 * start by binding `step` by name once, which p23 would have used to fill all
 * three requirements. Every round, each agent acts once, on what it saw at
 * the start of the round, so writes within a round are concurrent:
 *
 *   producers  draft a variant (sometimes unparseable), or publish
 *   consumers  settle a collision by binding one path, flip a dependency
 *              between following and pinning, or resolve a divergence
 *
 *   dune exec harness/swarm.exe -- [rounds] [seed]
 *
 * It reports what last-writer-wins would have lost, what the records model
 * reported instead, the collisions p23 would have unified silently, and how
 * much work agents shared through the memo table. */

open P24_substrate;
open Record;

let rounds = Array.length(Sys.argv) > 1 ? int_of_string(Sys.argv[1]) : 60;
let seed = Array.length(Sys.argv) > 2 ? int_of_string(Sys.argv[2]) : 7;
let rng = Random.State.make([|seed|]);
let pick = xs => List.nth(xs, Random.State.int(rng, List.length(xs)));
let chance = p => Random.State.float(rng, 1.0) < p;

let w = World.create();

let own = (namespace, actor): World.view => {namespace, logs: [actor]};
let app: World.view = {namespace: "app", logs: ["D", "E"]};

type producer = {
  actor,
  view: World.view,
  definition,
  variants: list(string),
  constant: definition,
  constant_text: string,
};

let producers = [
  {
    actor: "A",
    view: own("lib", "A"),
    definition: World.mint("A", "inc"),
    variants: ["\\x. x + step", "\\y. y + step", "\\x. step + x", "\\x. (x + step"],
    constant: World.mint("A", "one"),
    constant_text: "1",
  },
  {
    actor: "B",
    view: own("sim", "B"),
    definition: World.mint("B", "tick"),
    variants: ["\\s. step s", "\\t. step t", "\\s. step (step s)", "\\s. step s)"],
    constant: World.mint("B", "double"),
    constant_text: "\\s. s * 2",
  },
  {
    actor: "C",
    view: own("geo", "C"),
    definition: World.mint("C", "scale"),
    variants: ["\\x. x * step", "\\y. y * step", "\\x. step * x", "\\x. x *"],
    constant: World.mint("C", "two"),
    constant_text: "2",
  },
];

let consumers = ["D", "E"];
let app_definitions = [
  (World.mint("D", "p"), "tick (inc 1)"),
  (World.mint("D", "q"), "scale (inc 2)"),
  (World.mint("E", "r"), "tick (scale 3)"),
];

/* ---- metrics ------------------------------------------------------------ */

let records_written = ref(0);
let every_write: ref(list((actor, Hash.t))) = ref([]);
let concurrent_groups = ref(0); /* keys written by two or more actors in one round */
let concurrent_identical = ref(0); /* ... all writing the same record */
let lww_lost = ref(0); /* writes last-writer-wins would have dropped silently */
let divergent_seen = ref(0); /* (definition, key) divergences seen in app, per round */
let divergent_alike = ref(0); /* binding keys with several heads that resolved alike */
let refused_links = ref(0);
let collisions_seen = ref(0); /* (definition, name) collisions seen in app, per round */
let p23_would_unify = ref(0); /* ... where a by-name binding existed */
let publishes = ref(0);
let publishes_unchanged = ref(0); /* same linked hash as the previous publish */
let drafts_broken = ref(0);
let resolved_by_agents = ref(0);
let eval_lookups = ref(0); /* chains computed by an agent */
let eval_misses_first = ref(0); /* store misses in the first agent's pass */
let eval_misses_others = ref(0); /* store misses in later agents' passes */

/* ---- setup -------------------------------------------------------------- */

let all = () => World.index(w);

let () = {
  List.iter(
    p => {
      List.iter(
        ((c, src)) => {
          ignore(World.write(w, ~actor=p.actor, ~sees=all(), ~view=p.view, Home(c, p.view.namespace)));
          ignore(World.point(w, ~actor=p.actor, ~sees=all(), ~view=p.view, c, src));
          ignore(World.publish(w, ~sees=all(), ~view=p.view, c));
        },
        [(p.definition, List.hd(p.variants)), (p.constant, p.constant_text)],
      );
    },
    producers,
  );
  List.iter(
    ((c, src)) => {
      ignore(World.write(w, ~actor=c.owner, ~sees=all(), ~view=app, Home(c, "app")));
      ignore(World.point(w, ~actor=c.owner, ~sees=all(), ~view=app, c, src));
    },
    app_definitions,
  );
  let bind = (name, e) =>
    ignore(World.write(w, ~actor="D", ~sees=all(), ~view=app, Bind("app", [name], e)));
  List.iter(p => bind(p.definition.name, Published(p.definition)), producers);
  /* the by-name binding p23 would have used for every step */
  bind("step", Published(List.hd(producers).constant));
};

/* ---- one round ---------------------------------------------------------- */

let last_publish: Hashtbl.t(definition, Hash.t) = Hashtbl.create(8);

type write = {
  actor,
  key,
  hash: Hash.t,
};

let round = () => {
  let sees = all();
  let writes = ref([]);
  let write = (~actor, ~view, d) => {
    let h = World.write(w, ~actor, ~sees, ~view, d);
    writes := [{actor, key: key_of(d), hash: h}, ...writes^];
    every_write := [(actor, h), ...every_write^];
    incr(records_written);
  };
  /* producers */
  List.iter(
    p =>
      if (chance(0.5)) {
        let src = pick(p.variants);
        if (src == List.nth(p.variants, 3)) {
          incr(drafts_broken);
        };
        let th = Pipeline.text(w.st, src);
        write(~actor=p.actor, ~view=p.view, Point(p.definition, th));
      } else {
        let ch = World.run(w, sees, p.view, p.definition);
        switch (World.linked_of(ch), ch.text) {
        | (Some(lh), Some(th)) =>
          incr(publishes);
          if (Hashtbl.find_opt(last_publish, p.definition) == Some(lh)) {
            incr(publishes_unchanged);
          };
          Hashtbl.replace(last_publish, p.definition, lh);
          write(~actor=p.actor, ~view=p.view, Publish(p.definition, lh, th));
        | _ => ()
        };
      },
    producers,
  );
  /* consumers, each from the same snapshot */
  let chains = World.run_view(w, sees, app);
  List.iter(
    (ch: World.chain) => {
      divergent_seen := divergent_seen^ + List.length(ch.divergent);
      switch (ch.link) {
      | Some((s, None)) when s.failed => incr(refused_links)
      | _ => ()
      };
      List.iter(
        ((x, _)) => {
          incr(collisions_seen);
          if (World.heads_in(sees, app, K_binding("app", [x])) != []) {
            incr(p23_would_unify);
          };
        },
        ch.collisions,
      );
    },
    chains,
  );
  List.iter(
    actor => {
      let divergent = List.concat_map((ch: World.chain) => ch.divergent, chains);
      let collided =
        List.concat_map(
          (ch: World.chain) =>
            List.concat_map(((_, group)) => group, ch.collisions),
          chains,
        );
      if (divergent != [] && chance(0.7)) {
        /* resolve: pick one head's decision and supersede them all */
        let (path, hs) = pick(divergent);
        let d = (World.get_record(w, pick(hs))).decl;
        incr(resolved_by_agents);
        let h = World.append(w, ~actor, ~supersedes=hs, d);
        writes := [{actor, key: K_binding("app", path), hash: h}, ...writes^];
        every_write := [(actor, h), ...every_write^];
        incr(records_written);
      } else if (collided != [] && chance(0.8)) {
        /* settle one colliding path with the provider's own constant, or
           (sometimes) with another provider's */
        /* both consumers look at the same list, so they often pick the same
           path; they need not pick the same provider */
        let (r: World.requirement) = List.hd(collided);
        let provider =
          switch (List.find_opt(p => p.view.namespace == r.scope, producers)) {
          | Some(p) => chance(0.6) ? p : pick(producers)
          | None => pick(producers)
          };
        write(~actor, ~view=app, Bind("app", r.path, Published(provider.constant)));
      } else if (chance(0.15)) {
        /* reconsider the wiring: drop every path binding, so the names are
           looked up by name again and collide again */
        let paths =
          Hashtbl.fold(
            (k, _, acc) =>
              switch (k) {
              | K_binding("app", [_, _, ..._] as p) when World.heads_in(sees, app, k) != [] => [p, ...acc]
              | _ => acc
              },
            sees.by_key,
            [],
          );
        List.iter(p => write(~actor, ~view=app, Unbind("app", p)), List.sort(compare, paths));
      } else {
        /* flip one dependency between following and pinning */
        let p = pick(producers);
        let e =
          switch (Hashtbl.find_opt(last_publish, p.definition)) {
          | Some(lh) when chance(0.5) => Pinned(lh)
          | _ => Published(p.definition)
          };
        write(~actor, ~view=app, Bind("app", [p.definition.name], e));
      };
    },
    consumers,
  );
  /* concurrency accounting: keys written by more than one actor this round */
  let keys = List.sort_uniq(compare, List.map(x => x.key, writes^));
  List.iter(
    k => {
      let ws = List.filter(x => x.key == k, writes^);
      let actors = List.sort_uniq(compare, List.map(x => x.actor, ws));
      if (List.length(actors) > 1) {
        incr(concurrent_groups);
        let distinct = List.sort_uniq(Hash.compare, List.map(x => x.hash, ws));
        if (List.length(distinct) == 1) {
          incr(concurrent_identical);
        } else {
          lww_lost := lww_lost^ + List.length(distinct) - 1;
        };
      };
    },
    keys,
  );
  /* what each consumer sees after the round; the second pass should be all
     memo hits */
  let after = all();
  List.iteri(
    (i, _) => {
      let before = w.st.misses;
      let chs = World.run_view(w, after, app);
      eval_lookups := eval_lookups^ + List.length(chs);
      let m = w.st.misses - before;
      if (i == 0) {
        eval_misses_first := eval_misses_first^ + m;
      } else {
        eval_misses_others := eval_misses_others^ + m;
      };
    },
    consumers,
  );
  /* binding keys with several heads that nevertheless resolved alike */
  Hashtbl.iter(
    (k, _) =>
      switch (k) {
      | K_binding("app", _) =>
        let hs = World.heads_in(after, app, k);
        if (List.length(hs) > 1) {
          let ds = List.map(h => (World.get_record(w, h)).decl, hs);
          let resolves =
            List.map(
              fun
              | Bind(_, _, Published(c)) =>
                switch (Hashtbl.find_opt(last_publish, c)) {
                | Some(lh) => `T(lh)
                | None => `X
                }
              | Bind(_, _, Pinned(h)) => `T(h)
              | _ => `X,
              ds,
            );
          switch (resolves) {
          | [`T(a), ...rest] when List.for_all(r => r == `T(a), rest) =>
            incr(divergent_alike)
          | _ => ()
          };
        };
      | _ => ()
      },
    after.by_key,
  );
};

let () = {
  for (_ in 1 to rounds) {
    round();
  };
  let pr = (label, v) => Printf.printf("  %-58s %6d\n", label, v);
  Printf.printf("p24 swarm: %d rounds, seed %d, 3 producers, 2 consumers sharing one namespace\n\n", rounds, seed);
  print_endline("writes");
  pr("records written", records_written^);
  pr("keys written by two actors in one round", concurrent_groups^);
  pr("  ... with identical records (converged, no divergence)", concurrent_identical^);
  pr("  ... writes last-writer-wins would have dropped silently", lww_lost^);
  /* a write is lost if its record is not in its author's log, or if a
     record that replaced it does not cite it */
  let final = all();
  let cited = Hashtbl.create(64);
  Hashtbl.iter(
    (_, (r: Record.t)) => List.iter(h => Hashtbl.replace(cited, h, ()), r.supersedes),
    final.recs,
  );
  let lost =
    List.filter(
      ((a, h)) => {
        let in_log = Hashtbl.mem((Hashtbl.find(w.logs, a): World.log).members, h);
        let k = key_of((World.get_record(w, h)).decl);
        let is_head = List.mem(h, World.heads(final, ~from=World.actors(w), k));
        !in_log || !is_head && !Hashtbl.mem(cited, h);
      },
      every_write^,
    );
  pr("writes lost by the records model (checked)", List.length(lost));
  print_endline("\ndivergence (app, as seen at the start of each round)");
  pr("divergent bindings seen by a definition", divergent_seen^);
  pr("links refused for divergence", refused_links^);
  pr("binding keys with several heads that resolved alike", divergent_alike^);
  pr("divergences resolved by an agent", resolved_by_agents^);
  print_endline("\nnames (app, as seen at the start of each round)");
  pr("collisions reported", collisions_seen^);
  pr("  ... that p23 would have unified silently", p23_would_unify^);
  print_endline("\npublishing");
  pr("publishes", publishes^);
  pr("  ... with an unchanged linked hash (no downstream change)", publishes_unchanged^);
  pr("unparseable drafts (publish needs a link, so none published)", drafts_broken^);
  print_endline("\nshared work");
  pr("definition chains computed by consumers", eval_lookups^);
  pr("store misses, first consumer's pass", eval_misses_first^);
  pr("store misses, second consumer's pass", eval_misses_others^);
  pr("store hits / misses overall", w.st.hits);
  pr("", w.st.misses);
  pr("objects in the store", Hashtbl.length(w.st.objects));
};
