(* After phase 5: play the apps a party holds, in a browser, from disk.

   The page loads party.js (window.PARTY = {name, head, objects}, written by
   `p37 export`), rebuilds the store from those objects (each checked against
   its hash, as `p36` does when it loads a checkout), and lists every term at
   the head whose type is an app. The chosen app runs on the host's own
   functions (Host.load / step / view_value / node / subs), the same ones the
   scripted-run tests and `p37 run` use: its view becomes DOM elements, a
   canvas becomes SVG, and clicks, typing, keys and ticks become messages.
   The session (the model and the messages so far) is the page's state, as
   p34 decided: the substrate holds the app, not the running of it. *)

open Js_of_ocaml
module S = P37_substrate
module H = S.Host

let doc = Dom_html.document
let str = Js.string
let el tag = doc##createElement (str tag)
let text s = (doc##createTextNode (str s) :> Dom.node Js.t)
let svg tag : Dom_html.element Js.t =
  Js.Unsafe.meth_call doc "createElementNS"
    [| Js.Unsafe.inject (str "http://www.w3.org/2000/svg"); Js.Unsafe.inject (str tag) |]
let set (e : #Dom_html.element Js.t) k v = e##setAttribute (str k) (str v)
let by_id id = Js.Opt.get (doc##getElementById (str id)) (fun () -> failwith ("no #" ^ id))
let clear (e : #Dom.node Js.t) =
  let rec go () = Js.Opt.iter e##.firstChild (fun c -> ignore (e##removeChild c); go ()) in
  go ()

(* ---- the store, from window.PARTY ------------------------------------------------ *)

let party = Js.Unsafe.global##._PARTY
let st = S.Store.create ()
let head = Js.to_string party##.head
let name = Js.to_string party##.name

let undecoded = ref 0
let refused = ref 0
let sample = ref ""

let () =
  let objs = party##.objects in
  let keys = Js.to_array (Js.object_keys objs) in
  Array.iter
    (fun k ->
      let h = Js.to_string k in
      let s = Js.to_string (Js.Unsafe.get objs k) in
      match S.Disk.decode s with
      | Some o -> if not (S.Store.insert_verified st h o) then (incr refused; if !sample = "" then sample := h ^ " vs " ^ S.Store.hash_obj o)
      | None -> incr undecoded; if !sample = "" then sample := "undecodable: " ^ String.sub s 0 (min 80 (String.length s)))
    keys

(* every app at the head: (path, typed hash) *)
let apps () =
  S.Translate.flatten st (S.Translate.at st S.Store.L_typed head)
  |> List.filter (fun (_, th) -> H.is_app st th)
  |> List.map (fun (p, th) -> (String.concat "/" p, th))
  (* a package's own apps before those of its dependencies *)
  |> List.stable_sort (fun (a, _) (b, _) ->
         let dep s = String.length s >= 5 && String.sub s 0 5 = "deps/" in
         compare (dep a, a) (dep b, b))

(* ---- a session ---------------------------------------------------------------------- *)

type session = { app : H.app; path : string; mutable model : S.Value.t; mutable steps : int; mutable last : string }

let current : session option ref = ref None
let timers : Dom_html.interval_id list ref = ref []

let rec render_node dispatch (n : H.node) : Dom.node Js.t =
  match n with
  | H.Txt s -> text s
  | H.El (tag, attrs, kids) ->
    let e = el tag in
    List.iter
      (fun a ->
        match a with
        | H.Class c -> List.iter (fun k -> if k <> "" then e##.classList##add (str k)) (String.split_on_char ' ' c)
        | H.Style (k, v) -> ignore (Js.Unsafe.meth_call e##.style "setProperty" [| Js.Unsafe.inject (str k); Js.Unsafe.inject (str v) |])
        | H.OnClick msg ->
          e##.classList##add (str "clickable");
          e##.onclick := Dom_html.handler (fun ev -> Dom_html.stopPropagation ev; dispatch (fun () -> msg); Js._false)
        | H.OnInput f ->
          Js.Unsafe.set e "oninput"
            (Dom_html.handler (fun _ ->
                 let v = Js.to_string (Js.Unsafe.get e "value") in
                 dispatch (fun () -> S.Pipeline.apply st f (S.Value.Text v));
                 Js._true))
        | H.Val v -> Js.Unsafe.set e "value" (str v); set e "value" v
        (* p37, after phase 12: a box's title is also its placeholder, so a
           person sees what to type, not only on hover (what p37 use shows) *)
        | H.Title t -> set e "title" t; set e "placeholder" t)
      attrs;
    List.iter (fun k -> Dom.appendChild e (render_node dispatch k)) kids;
    (e :> Dom.node Js.t)
  | H.Canvas (w, h, shapes) ->
    let s = svg "svg" in
    set s "width" (string_of_int w); set s "height" (string_of_int h);
    set s "viewBox" (Printf.sprintf "0 0 %d %d" w h); set s "class" "canvas";
    List.iter
      (fun sh ->
        let e =
          match sh with
          | H.Rect (x, y, w, h, c) ->
            let e = svg "rect" in
            List.iter (fun (k, v) -> set e k v) [ ("x", string_of_int x); ("y", string_of_int y); ("width", string_of_int w); ("height", string_of_int h); ("fill", c) ];
            e
          | H.Circle (x, y, r, c) ->
            let e = svg "circle" in
            List.iter (fun (k, v) -> set e k v) [ ("cx", string_of_int x); ("cy", string_of_int y); ("r", string_of_int r); ("fill", c) ];
            e
          | H.Label (x, y, t, c) ->
            let e = svg "text" in
            List.iter (fun (k, v) -> set e k v) [ ("x", string_of_int x); ("y", string_of_int y); ("fill", c) ];
            Dom.appendChild e (text t);
            e
        in
        Dom.appendChild s e)
      shapes;
    (s :> Dom.node Js.t)
  | H.Bad m -> text ("[" ^ m ^ "]")

let short v = let s = S.Value.show v in if String.length s > 1500 then String.sub s 0 1500 ^ " …" else s

let rec draw () =
  match !current with
  | None -> ()
  | Some ses ->
    let stage = by_id "stage" in
    clear stage;
    (try Dom.appendChild stage (render_node dispatch (H.node (H.view_value st ses.app ses.model)))
     with e -> Dom.appendChild stage (text ("the view failed: " ^ Printexc.to_string e)));
    let info = by_id "model" in
    clear info;
    Dom.appendChild info (text (Printf.sprintf "%s · %d message(s)%s\n\nmodel: %s" ses.path ses.steps
      (if ses.last = "" then "" else "\n" ^ ses.last) (short ses.model)));
    subscribe ses

(* apply a message; a message that cannot be computed, or an update that
   reaches a hole, leaves the model as it was and says why *)
and dispatch (msg : unit -> S.Value.t) =
  match !current with
  | None -> ()
  | Some ses ->
    (try
       let m = msg () in
       match H.step st ses.app ses.model m with
       | S.Value.Indet why -> ses.last <- "the update did not finish: " ^ why
       | next -> ses.model <- next; ses.steps <- ses.steps + 1; ses.last <- "last message: " ^ short m
     with e -> ses.last <- "the message failed: " ^ Printexc.to_string e);
    draw ()

and subscribe ses =
  List.iter (fun t -> Dom_html.window##clearInterval t) !timers;
  timers := [];
  Dom_html.window##.onkeydown := Dom_html.no_handler;
  let subs = try H.subs st ses.app ses.model with _ -> [] in
  List.iter
    (function
      | H.Every (ms, msg) ->
        timers := Dom_html.window##setInterval (Js.wrap_callback (fun () -> dispatch (fun () -> msg))) (float_of_int (max ms 16)) :: !timers
      | H.Keys f ->
        Dom_html.window##.onkeydown :=
          Dom_html.handler (fun ev ->
              let key = Js.Optdef.case ev##.key (fun () -> "") Js.to_string in
              let typing = Js.Opt.case ev##.target (fun () -> false) (fun t -> String.lowercase_ascii (Js.to_string t##.tagName) = "input") in
              if typing then Js._true
              else (dispatch (fun () -> S.Pipeline.apply st f (S.Value.Text key)); Js._false)))
    subs

let start path th =
  match H.load st th with
  | Ok app -> current := Some { app; path; model = app.H.init; steps = 0; last = "" }; draw ()
  | Error m -> let stage = by_id "stage" in clear stage; Dom.appendChild stage (text ("cannot run " ^ path ^ ": " ^ m))

let diagnose () =
  let n = Hashtbl.length st.S.Store.objects in
  let typed = try S.Translate.flatten st (S.Translate.at st S.Store.L_typed head) with e -> [ ([ "!" ^ Printexc.to_string e ], "") ] in
  let fails =
    List.filter_map
      (fun (p, h) ->
        match S.Store.get st h with
        | Some (S.Store.Failure (_, m)) -> Some (String.concat "/" p ^ ": " ^ m)
        | Some (S.Store.Typed _) -> None
        | Some o -> Some (String.concat "/" p ^ ": " ^ S.Store.show_obj o)
        | None -> Some (String.concat "/" p ^ ": missing"))
      typed
  in
  Printf.sprintf " · %d undecoded, %d refused (%s) · %d objects, %d typed terms, %d not typed%s" !undecoded !refused !sample n (List.length typed) (List.length fails)
    (match fails with f :: _ -> " (first: " ^ (if String.length f > 200 then String.sub f 0 200 else f) ^ ")" | [] -> "")

let () =
  let all = apps () in
  if all = [] then Dom.appendChild (by_id "party") (text (diagnose ()));
  let pick = by_id "apps" in
  Dom.appendChild (by_id "party") (text (Printf.sprintf "%s at #%s · %d app(s)" name (String.sub head 0 8) (List.length all)));
  List.iter
    (fun (p, _) ->
      let o = el "option" in
      set o "value" p;
      Dom.appendChild o (text p);
      Dom.appendChild pick o)
    all;
  let choose () =
    let p = Js.to_string (Js.Unsafe.get pick "value") in
    match List.assoc_opt p all with Some th -> start p th | None -> ()
  in
  Js.Unsafe.set pick "onchange" (Dom_html.handler (fun _ -> choose (); Js._true));
  (by_id "reset")##.onclick := Dom_html.handler (fun _ -> choose (); Js._false);
  (* ?app=PATH picks one; otherwise the first *)
  let want = Js.Optdef.case (Js.Unsafe.global##.location##.search) (fun () -> "") Js.to_string in
  let want = match String.index_opt want '=' with Some i -> String.sub want (i + 1) (String.length want - i - 1) | None -> "" in
  (match List.assoc_opt want all with
   | Some _ -> Js.Unsafe.set pick "value" (str want)
   | None -> ());
  if all = [] then Dom.appendChild (by_id "stage") (text "no apps at this party's head") else choose ()
