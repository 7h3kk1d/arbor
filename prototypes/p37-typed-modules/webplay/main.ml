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

(* p37, after phase 12: the view is patched into the page, not rebuilt.
   Rebuilding every element on every message replaced the button under the
   mouse between press and release, so while a game ticked (lanterns: about
   60 messages a second) no click landed and the person could not leave it;
   it also took the focus out of a text box after one key. Elements whose
   tag is unchanged are kept and their attributes, handlers and children
   brought up to date; a box's value is set only when it differs, so the
   caret stays where the person put it. *)

let tag_of (n : Dom.node Js.t) =
  if n##.nodeType = Dom.ELEMENT then Some (String.lowercase_ascii (Js.to_string (Js.Unsafe.get n "tagName"))) else None

let fresh_node (n : H.node) : Dom.node Js.t =
  match n with
  | H.Txt s -> text s
  | H.El (tag, _, _) -> (el tag :> Dom.node Js.t)
  | H.Canvas _ -> (svg "svg" :> Dom.node Js.t)
  | H.Bad m -> text ("[" ^ m ^ "]")

let shape_node sh =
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

(* does the existing DOM node [d] already have the kind [n] needs? *)
let fits (d : Dom.node Js.t) (n : H.node) =
  match n, tag_of d with
  | H.Txt _, None | H.Bad _, None -> d##.nodeType = Dom.TEXT
  | H.El (tag, _, _), Some t -> t = String.lowercase_ascii tag
  | H.Canvas _, Some "svg" -> true
  | _ -> false

let rec patch dispatch (d : Dom.node Js.t) (n : H.node) : unit =
  match n with
  | H.Txt s | H.Bad s ->
    let s = (match n with H.Bad _ -> "[" ^ s ^ "]" | _ -> s) in
    if Js.to_string (Js.Unsafe.get d "data") <> s then Js.Unsafe.set d "data" (str s)
  | H.El (_, attrs, kids) ->
    let e : Dom_html.element Js.t = Js.Unsafe.coerce d in
    let cls = ref [] and style = ref [] and click = ref None and input = ref None and value = ref None and title = ref None in
    List.iter
      (function
        | H.Class c -> cls := List.filter (( <> ) "") (String.split_on_char ' ' c) @ !cls
        | H.Style (k, v) -> style := (k ^ ": " ^ v) :: !style
        | H.OnClick m -> click := Some m; cls := "clickable" :: !cls
        | H.OnInput f -> input := Some f
        | H.Val v -> value := Some v
        | H.Title t -> title := Some t)
      attrs;
    let set_attr k = function
      | Some v -> if Js.Opt.case (e##getAttribute (str k)) (fun () -> true) (fun o -> Js.to_string o <> v) then set e k v
      | None -> e##removeAttribute (str k)
    in
    set_attr "class" (match !cls with [] -> None | l -> Some (String.concat " " (List.rev l)));
    set_attr "style" (match !style with [] -> None | l -> Some (String.concat "; " (List.rev l)));
    set_attr "title" !title;
    (* a box's title is also its placeholder, so a person sees what to type *)
    set_attr "placeholder" !title;
    (match !value with
     | Some v -> if Js.to_string (Js.Unsafe.get e "value") <> v then Js.Unsafe.set e "value" (str v)
     | None -> ());
    (match !click with
     | Some msg -> e##.onclick := Dom_html.handler (fun ev -> Dom_html.stopPropagation ev; dispatch (fun () -> msg); Js._false)
     | None -> e##.onclick := Dom_html.no_handler);
    (match !input with
     | Some f ->
       Js.Unsafe.set e "oninput"
         (Dom_html.handler (fun _ ->
              let v = Js.to_string (Js.Unsafe.get e "value") in
              dispatch (fun () -> S.Pipeline.apply st f (S.Value.Text v));
              Js._true))
     | None -> Js.Unsafe.set e "oninput" Js.null);
    patch_kids dispatch d kids
  | H.Canvas (w, h, shapes) ->
    let s : Dom_html.element Js.t = Js.Unsafe.coerce d in
    set s "width" (string_of_int w); set s "height" (string_of_int h);
    set s "viewBox" (Printf.sprintf "0 0 %d %d" w h); set s "class" "canvas";
    (* shapes take no clicks, so redrawing them loses nothing *)
    clear s;
    List.iter (fun sh -> Dom.appendChild s (shape_node sh)) shapes

and patch_kids dispatch (parent : Dom.node Js.t) (kids : H.node list) =
  let existing = Dom.list_of_nodeList parent##.childNodes in
  let rec go olds news =
    match olds, news with
    | _, [] -> List.iter (fun o -> ignore (parent##removeChild o)) olds
    | o :: orest, n :: nrest when fits o n -> patch dispatch o n; go orest nrest
    | o :: orest, n :: nrest ->
      let f = fresh_node n in
      ignore (parent##replaceChild f o);
      patch dispatch f n;
      go orest nrest
    | [], n :: nrest ->
      let f = fresh_node n in
      Dom.appendChild parent f;
      patch dispatch f n;
      go [] nrest
  in
  go existing kids

let short v = let s = S.Value.show v in if String.length s > 1500 then String.sub s 0 1500 ^ " …" else s

let sub_key = ref ""
let keys_fn : S.Value.t option ref = ref None

let rec draw () =
  match !current with
  | None -> ()
  | Some ses ->
    let stage = by_id "stage" in
    (try patch_kids dispatch (stage :> Dom.node Js.t) [ H.node (H.view_value st ses.app ses.model) ]
     with e -> clear stage; Dom.appendChild stage (text ("the view failed: " ^ Printexc.to_string e)));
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

(* the app's subscriptions, renewed only when they change: renewing them on
   every message restarted a tick's interval each time it fired (and on every
   key), and replaced the key handler under a key being held *)
and subscribe ses =
  let subs = try H.subs st ses.app ses.model with _ -> [] in
  let k =
    String.concat ";"
      (List.map (function H.Every (ms, msg) -> string_of_int ms ^ ":" ^ S.Value.show msg | H.Keys _ -> "keys") subs)
  in
  keys_fn := List.fold_left (fun acc s -> match s with H.Keys f -> Some f | _ -> acc) None subs;
  if k <> !sub_key then begin
    sub_key := k;
    List.iter (fun t -> Dom_html.window##clearInterval t) !timers;
    timers := [];
    List.iter
      (function
        | H.Every (ms, msg) ->
          timers := Dom_html.window##setInterval (Js.wrap_callback (fun () -> dispatch (fun () -> msg))) (float_of_int (max ms 16)) :: !timers
        | H.Keys _ -> ())
      subs
  end

(* keys go to the app unless the person is typing in a box or using the page
   (the app picker, Tab to move focus, a shortcut with a modifier) *)
let () =
  Dom_html.window##.onkeydown :=
    Dom_html.handler (fun ev ->
        match !keys_fn with
        | None -> Js._true
        | Some f ->
          let key = Js.Optdef.case ev##.key (fun () -> "") Js.to_string in
          let tag = Js.Opt.case ev##.target (fun () -> "") (fun t -> String.lowercase_ascii (Js.to_string t##.tagName)) in
          let editable = Js.Opt.case ev##.target (fun () -> false) (fun t -> Js.to_bool (Js.Unsafe.get t "isContentEditable")) in
          let modded = Js.to_bool ev##.ctrlKey || Js.to_bool ev##.metaKey || Js.to_bool ev##.altKey in
          if List.mem tag [ "input"; "textarea"; "select" ] || editable || modded || key = "Tab" then Js._true
          else (dispatch (fun () -> S.Pipeline.apply st f (S.Value.Text key)); Js._false))

let start path th =
  match H.load st th with
  | Ok app ->
    (* a new app starts from an empty stage and its own subscriptions *)
    clear (by_id "stage");
    sub_key := "\000";
    current := Some { app; path; model = app.H.init; steps = 0; last = "" };
    draw ()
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
