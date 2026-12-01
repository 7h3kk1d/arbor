/* p36: the task board, shared by a run's agents.
 *
 * A directory (`$ARBOR_BOARD`), one subdirectory per task, so each part is a
 * file and every write is atomic:
 *
 *   <board>/<id>/task        a title line, then the body
 *   <board>/<id>/role        who may take it: "any", or a role or party name
 *   <board>/<id>/claim/by    who took it (the directory's creation is the claim:
 *                            mkdir is atomic, so two agents cannot both take it)
 *   <board>/<id>/proposal    "<checkout> <head>": work offered for a maintainer to merge
 *   <board>/<id>/done        the evidence it is done
 *   <board>/<id>/comments    "party: text" lines
 *   <board>/../friction.jsonl   friction reports, one JSON object a line
 *
 * Agents see only this: the plan, the schedule and the other briefs are
 * not on the board. */

open P37_substrate;

let (+/+) = Filename.concat;

type task = {
  id: string,
  title: string,
  body: string,
  role: string,
  claimed_by: option(string),
  proposal: option(string),
  done_: option(string),
  comments: list(string),
};

let read_opt = p => Sys.file_exists(p) ? Some(String.trim(Disk.read_file(p))) : None;

let load = (board, id): option(task) => {
  let d = board +/+ id;
  switch (read_opt(d +/+ "task")) {
  | None => None
  | Some(t) =>
    let (title, body) =
      switch (String.index_opt(t, '\n')) {
      | Some(i) => (String.sub(t, 0, i), String.trim(String.sub(t, i + 1, String.length(t) - i - 1)))
      | None => (t, "")
      };
    Some({
      id,
      title,
      body,
      role: Option.value(read_opt(d +/+ "role"), ~default="any"),
      claimed_by: read_opt(d +/+ "claim" +/+ "by"),
      proposal: read_opt(d +/+ "proposal"),
      done_: read_opt(d +/+ "done"),
      comments:
        switch (read_opt(d +/+ "comments")) {
        | Some(c) => List.filter(l => l != "", String.split_on_char('\n', c))
        | None => []
        },
    });
  };
};

let all = (board): list(task) =>
  if (!Sys.file_exists(board)) {
    [];
  } else {
    Array.to_list(Sys.readdir(board))
    |> List.sort(compare)
    |> List.filter_map(id => Sys.is_directory(board +/+ id) ? load(board, id) : None);
  };

let state = (t: task) =>
  switch (t.done_, t.proposal, t.claimed_by) {
  | (Some(_), _, _) => "done"
  | (None, Some(_), _) => "proposed"
  | (None, None, Some(_)) => "claimed"
  | _ => "open"
  };

let add = (board, ~id, ~title, ~body, ~role) => {
  Disk.write_file(board +/+ id +/+ "task", title ++ "\n" ++ body);
  Disk.write_file(board +/+ id +/+ "role", role);
};

/* Ok, or why not */
let claim = (board, ~party, ~roles: list(string), id): result(unit, string) =>
  switch (load(board, id)) {
  | None => Error("no task " ++ id)
  | Some(t) when t.role != "any" && !List.mem(t.role, [party, ...roles]) => Error(id ++ " is for " ++ t.role)
  | Some(_) =>
    switch (Sys.mkdir(board +/+ id +/+ "claim", 0o755)) {
    | () =>
      Disk.write_file(board +/+ id +/+ "claim" +/+ "by", party);
      Ok();
    | exception (Sys_error(_)) =>
      Error(id ++ " is already claimed by " ++ Option.value(read_opt(board +/+ id +/+ "claim" +/+ "by"), ~default="someone"))
    }
  };

let mine = (t: task, party) => t.claimed_by == Some(party);

let comment = (board, ~party, id, text) => Disk.append_file(board +/+ id +/+ "comments", party ++ ": " ++ text ++ "\n");
let propose = (board, id, ~checkout, ~head) => Disk.write_file(board +/+ id +/+ "proposal", checkout ++ " " ++ head);
let finish = (board, id, evidence) => Disk.write_file(board +/+ id +/+ "done", evidence);

let friction = (board, ~party, text) =>
  Disk.append_file(
    Filename.dirname(board) +/+ "friction.jsonl",
    Report.json_obj([
      ("party", Report.json_string(party)),
      ("t", Printf.sprintf("%.0f", Unix.gettimeofday())),
      ("text", Report.json_string(text)),
    ])
    ++ "\n",
  );

let show = (t: task) =>
  Printf.sprintf(
    "%s  [%s%s]  %s%s",
    t.id,
    state(t),
    Option.fold(~none="", ~some=b => " by " ++ b, t.claimed_by),
    t.title,
    t.role == "any" ? "" : "  (for " ++ t.role ++ ")",
  );
