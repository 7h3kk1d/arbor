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

(* ---- gnome-dig: an app compiled to WebAssembly (window.APP_WASM, for window.APP_WASM_PATH) ----
   Its model lives in the module; update, view and subscriptions run there. The view and the
   subscriptions come back through memory (Towasm's bridge), decoded by Wasmview into the very
   values the VM would give, so everything below draws them as before. *)
type compiled = { x : Js.Unsafe.any; msg : S.Ty.t; view_ty : S.Ty.t; subs_ty : S.Ty.t; wcx : S.Towasm.cx }
let compiled : compiled option ref = ref None
let compiled_note = ref "no compiled app"

let wasm_reader (c : compiled) : S.Wasmview.reader =
  let buf = Js.Unsafe.get (Js.Unsafe.get c.x "memory") "buffer" in
  let f64 = Js.Unsafe.new_obj Js.Unsafe.global##._Float64Array [| Js.Unsafe.inject buf |] in
  let u8 = Js.Unsafe.new_obj Js.Unsafe.global##._Uint8Array [| Js.Unsafe.inject buf |] in
  { S.Wasmview.slot = (fun off -> Js.float_of_number (Js.Unsafe.get f64 (off / 8)));
    byte = (fun off -> (Js.Unsafe.get u8 off : int));
    handle = (fun k -> Obj.repr (Js.Unsafe.meth_call c.x "handle" [| Js.Unsafe.inject k |])) }

let wasm_decode c ty = S.Wasmview.decode c.wcx c.msg ty (wasm_reader c)

(* apply a function value: the module's (a foreign value) through its exports, else the VM's *)
let apply_fn (f : S.Value.t) (arg : S.Value.t) : S.Value.t =
  match S.Wasmview.foreign f, !compiled with
  | Some fo, Some c ->
    let wrap m = S.Value.Foreign (Obj.repr { S.Wasmview.r = Obj.repr m; unit_result = None }) in
    (match arg with
     | S.Value.Text t ->
       let u8 = Js.Unsafe.new_obj Js.Unsafe.global##._Uint8Array [| Js.Unsafe.inject (Js.Unsafe.get (Js.Unsafe.get c.x "memory") "buffer") |] in
       String.iteri (fun k ch -> Js.Unsafe.set u8 k (Char.code ch)) t;
       wrap (Js.Unsafe.meth_call c.x "app_apply_text" [| Js.Unsafe.inject (Obj.magic fo.r : Js.Unsafe.any); Js.Unsafe.inject (String.length t) |])
     | S.Value.Float x -> wrap (Js.Unsafe.meth_call c.x "app_apply_float" [| Js.Unsafe.inject (Obj.magic fo.r : Js.Unsafe.any); Js.Unsafe.inject (Js.number_of_float x) |])
     | S.Value.Record [] ->
       (match fo.unit_result with
        | Some b ->
          ignore (Js.Unsafe.meth_call c.x ("app_apply_unit_" ^ S.Towasm.type_key c.wcx b) [| Js.Unsafe.inject (Obj.magic fo.r : Js.Unsafe.any) |]);
          wasm_decode c b
        | None -> S.Value.Indet "a compiled function of {} with no known result")
     | _ -> S.Value.Indet "a compiled function applied to that")
  | _ -> S.Pipeline.apply st f arg

(* the module for an app, if the page carries one for this path *)
let load_compiled path th : compiled option =
  (* (by string: jsoo reads ##._APP_WASM as window.APP, the part after the last underscore dropped) *)
  let w = Js.Unsafe.get Js.Unsafe.global "APP_WASM" and p = Js.Unsafe.get Js.Unsafe.global "APP_WASM_PATH" in
  let say m = compiled_note := m; Js_of_ocaml.Firebug.console##log (Js.string ("compiled app: " ^ m)) in
  if Js.to_string (Js.typeof w) <> "string" then (say ("APP_WASM is a " ^ Js.to_string (Js.typeof w)); None)
  else if Js.to_string p <> path then (say ("for " ^ Js.to_string p ^ ", not " ^ path); None)
  else
    match S.Store.get st th with
    | Some (S.Store.Typed (_, ty)) ->
      (match H.app_type ty with
       | Some shape ->
         let bytes = Js.Unsafe.fun_call
             (Js.Unsafe.js_expr "(function(b){var s=atob(b),a=new Uint8Array(s.length);for(var i=0;i<s.length;i++)a[i]=s.charCodeAt(i);return a;})")
             [| Js.Unsafe.inject w |] in
         let m = Js.Unsafe.new_obj (Js.Unsafe.get Js.Unsafe.global##._WebAssembly "Module") [| Js.Unsafe.inject bytes |] in
         let inst = Js.Unsafe.new_obj (Js.Unsafe.get Js.Unsafe.global##._WebAssembly "Instance") [| Js.Unsafe.inject m; Js.Unsafe.inject (Js.Unsafe.obj [||]) |] in
         let x = Js.Unsafe.get inst "exports" in
         ignore (Js.Unsafe.meth_call x "app_init" [||]);
         say "running compiled";
         let msg = shape.H.msg in
         Some { x; msg; wcx = S.Towasm.make_cx st;
                view_ty = S.Ty.Data (S.Ty.HRef (H.node_hash ()), [ msg ]);
                subs_ty = S.Ty.List (S.Ty.Data (S.Ty.HRef (H.hash_of "Sub"), [ msg ])) }
       | None -> say "not an app type"; None)
    | _ -> say "no typed term"; None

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
(* gnome-dig: the app's `Every ms` timers, run from one requestAnimationFrame
   loop: each frame fires every timer that came due since the last (at most
   four times, so a slow frame does not snowball), then draws once if
   anything changed. A timer under 17 ms fires once a display frame. *)
type timer = { ms : float; msg : S.Value.t; first : bool; mutable due : float }
let timers : timer list ref = ref []
let dirty = ref false

(* p37, after phase 12: what reached the app, by kind (the browser driver,
   p37 use --browser, checks a click or a key against these), and the
   session as gestures (Use's), for a person's report *)
type counts = { mutable clicks : int; mutable inputs : int; mutable keys : int; mutable ticks : int }
let counts = { clicks = 0; inputs = 0; keys = 0; ticks = 0 }

(* the browser driver pauses the timers so a check gives the same result every
   run (as `p37 use` does, where only `tick` moves them); `tick N` then lets
   the first timer fire N times. A person's page is never paused. *)
let paused = ref false
let allowance = ref 0

(* newest first; a run of typing into one box, or of ticks, is one gesture *)
type recorded = RGesture of string | RType of int * string | RTick of int
let recorded : recorded list ref = ref []
let record r =
  recorded :=
    (match r, !recorded with
     | RType (i, _), RType (j, _) :: rest when i = j -> r :: rest
     | RTick _, RTick n :: rest -> RTick (n + 1) :: rest
     | _ -> r :: !recorded)
let gestures () =
  List.rev_map (function RGesture g -> g | RType (_, g) -> g | RTick 1 -> "tick" | RTick n -> "tick " ^ string_of_int n) !recorded

(* the controls on the stage, in view order, as Use counts them: elements the
   app gave a click (buttons) or an input (boxes), not those inside another *)
let controls_js =
  Js.Unsafe.js_expr
    "(function (k) { var st = document.getElementById('stage');\n\
     return Array.prototype.filter.call(st.querySelectorAll('[data-control]'), function (e) {\n\
       for (var p = e.parentElement; p && p !== st; p = p.parentElement) if (p.hasAttribute('data-control')) return false;\n\
       return e.getAttribute('data-control') === k; }); })"

let controls_on_page kind : Dom_html.element Js.t list =
  Array.to_list (Js.to_array (Js.Unsafe.fun_call controls_js [| Js.Unsafe.inject (str kind) |]))

let index_on_page kind (e : Dom_html.element Js.t) =
  let rec go i = function [] -> None | x :: rest -> if x == e then Some i else go (i + 1) rest in
  go 0 (controls_on_page kind)

(* p37, after phase 12: the view is patched into the page, not rebuilt.
   Rebuilding every element on every message replaced the button under the
   mouse between press and release, so while a game ticked (lanterns: about
   60 messages a second) no click landed and the person could not leave it;
   it also took the focus out of a text box after one key. Elements whose
   tag is unchanged are kept and their attributes, handlers and children
   brought up to date; a box's value is set only when it differs, so the
   caret stays where the person put it. *)

(* gnome-dig: where a frame's time goes. Each part's last 600 samples (ms). *)
let now () : float = Js.to_float (Js.Unsafe.meth_call (Js.Unsafe.global##.performance) "now" [||])
let perf_parts = [ "step"; "view"; "node"; "dom"; "paint"; "info"; "subs"; "frame" ]
let perf_tbl : (string, float array * int ref) Hashtbl.t = Hashtbl.create 8
let () = List.iter (fun p -> Hashtbl.replace perf_tbl p (Array.make 600 0., ref 0)) perf_parts
let psample part ms = let a, n = Hashtbl.find perf_tbl part in a.(!n mod 600) <- ms; incr n
let timed part f = let t0 = now () in let r = f () in psample part (now () -. t0); r
let perf_json () =
  let one p =
    let a, n = Hashtbl.find perf_tbl p in
    let k = min !n 600 in
    if k = 0 then Printf.sprintf "\"%s\": null" p else begin
      let s = Array.sub a 0 k in Array.sort compare s;
      let mean = Array.fold_left ( +. ) 0. s /. float_of_int k in
      Printf.sprintf "\"%s\": {\"n\": %d, \"median\": %.3f, \"p90\": %.3f, \"max\": %.3f, \"mean\": %.3f}" p !n s.(k / 2) s.(k * 9 / 10) s.(k - 1) mean
    end in
  "{" ^ String.concat ", " (List.map one perf_parts) ^ "}"

let tag_of (n : Dom.node Js.t) =
  if n##.nodeType = Dom.ELEMENT then Some (String.lowercase_ascii (Js.to_string (Js.Unsafe.get n "tagName"))) else None

let fresh_node (n : H.node) : Dom.node Js.t =
  match n with
  | H.Txt s -> text s
  | H.El (tag, _, _) -> (el tag :> Dom.node Js.t)
  | H.Canvas _ -> (svg "svg" :> Dom.node Js.t)
  | H.Paint _ -> (el "canvas" :> Dom.node Js.t)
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
  | H.Paint _, Some "canvas" -> true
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
    set_attr "data-control" (match !click, !input with Some _, _ -> Some "button" | None, Some _ -> Some "box" | _ -> None);
    set_attr "style" (match !style with [] -> None | l -> Some (String.concat "; " (List.rev l)));
    set_attr "title" !title;
    (* a box's title is also its placeholder, so a person sees what to type *)
    set_attr "placeholder" !title;
    (match !value with
     | Some v -> if Js.to_string (Js.Unsafe.get e "value") <> v then Js.Unsafe.set e "value" (str v)
     | None -> ());
    (match !click with
     | Some msg ->
       e##.onclick :=
         Dom_html.handler (fun ev ->
             Dom_html.stopPropagation ev;
             counts.clicks <- counts.clicks + 1;
             (match !current, index_on_page "button" e with
              | Some ses, Some i -> Option.iter (fun g -> record (RGesture g)) (S.Use.gesture_of_click st ses.app ses.model i)
              | _ -> ());
             dispatch (fun () -> msg);
             Js._false)
     | None -> e##.onclick := Dom_html.no_handler);
    (match !input with
     | Some f ->
       Js.Unsafe.set e "oninput"
         (Dom_html.handler (fun _ ->
              let v = Js.to_string (Js.Unsafe.get e "value") in
              counts.inputs <- counts.inputs + 1;
              (match !current, index_on_page "box" e with
               | Some ses, Some i -> Option.iter (fun g -> record (RType (i, g))) (S.Use.gesture_of_type st ses.app ses.model i v)
               | _ -> ());
              dispatch (fun () -> apply_fn f (S.Value.Text v));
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

  | H.Paint (w, h, ds) ->
    let c : Dom_html.element Js.t = Js.Unsafe.coerce d in
    if Js.to_string c##.className <> "painting" then c##.className := str "painting";
    let resolve fn arg =
      match apply_fn fn arg with
      | S.Value.Indet _ -> None (* not computed: painted blank this frame, tried again next *)
      | v -> Some (List.filter_map H.draw (H.list v))
    in
    timed "paint" (fun () -> P37_paint.Paint.paint ~resolve c w h ds)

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
let keyups_fn : S.Value.t option ref = ref None
let frame_fn : S.Value.t option ref = ref None
(* the page's own frames-a-second: when each of the last frames was drawn *)
let drawn_at : float Queue.t = Queue.create ()

(* the current view's value: the module's, decoded, or the VM's *)
let view_of ses =
  match !compiled with
  | Some c -> ignore (Js.Unsafe.meth_call c.x "app_view" [||]); wasm_decode c c.view_ty
  | None -> H.view_value st ses.app ses.model

(* gnome-dig: a compiled app whose view is a painting is painted straight from its bytes (Paint.paint_bytes): the place of Paint
   among Node's constructors, what each of Draw's places stands for, and the type of a layer's draws (for its app_apply_unit_
   export), worked out once from the declarations *)
let bytes_plan : (int * P37_paint.Paint.kind array * string) option option ref = ref None
let plan_of (c : compiled) =
  match !bytes_plan with
  | Some p -> p
  | None ->
    let p =
      match S.Towasm.norm c.wcx c.view_ty with
      | S.Ty.Data (S.Ty.HRef node_h, _) ->
        (match S.Towasm.decl c.wcx node_h with
         | Some (_, cs) ->
           let rec find k = function [] -> None | (n, fts) :: rest -> if n = "Paint" then Some (k, fts) else find (k + 1) rest in
           (match find 0 cs with
            | Some (k, [ _; _; lt ]) ->
              (match S.Towasm.norm c.wcx lt with
               | S.Ty.List (S.Ty.Data (S.Ty.HRef draw_h, _)) as lt ->
                 (match S.Towasm.decl c.wcx draw_h with
                  | Some (_, dcs) -> Some (k, Array.of_list (List.map (fun (n, _) -> P37_paint.Paint.kind_of_name n) dcs), "app_apply_unit_" ^ S.Towasm.type_key c.wcx lt)
                  | None -> None)
               | _ -> None)
            | _ -> None)
         | None -> None)
      | _ -> None in
    bytes_plan := Some p; p

(* paint the compiled view from its bytes if it is a painting: true if it was *)
let paint_compiled_bytes (c : compiled) (stage : Dom_html.element Js.t) : bool =
  match plan_of c with
  | None -> false
  | Some (paint_tag, kinds, apply_name) ->
    let len = timed "view" (fun () -> (Js.Unsafe.meth_call c.x "app_view" [||] : int)) in
    let mem () = Js.Unsafe.get (Js.Unsafe.get c.x "memory") "buffer" in
    let b = timed "node" (fun () -> P37_paint.Paint.copy_out (mem ()) len) in
    if int_of_float (P37_paint.Paint.num b 0) <> paint_tag then false
    else begin
      let w = int_of_float (P37_paint.Paint.num b 8) and h = int_of_float (P37_paint.Paint.num b 16) in
      let canvas =
        match Js.Opt.to_option stage##.firstChild with
        | Some n when Js.to_string (Js.Unsafe.get n "className") = "painting" && Js.to_string (Js.Unsafe.get n "tagName") = "CANVAS" -> (Js.Unsafe.coerce n : Dom_html.element Js.t)
        | _ -> clear stage; let cv = Dom_html.createCanvas Dom_html.document in cv##.className := str "painting"; Dom.appendChild stage cv; (cv :> Dom_html.element Js.t) in
      let layer hk =
        let f = Js.Unsafe.meth_call c.x "handle" [| Js.Unsafe.inject hk |] in
        let n = (Js.Unsafe.meth_call c.x apply_name [| Js.Unsafe.inject f |] : int) in
        Some (P37_paint.Paint.copy_out (mem ()) n) in
      (* a measure's function of the width (Host's Measure): the module's apply for a function of a Float to the draws *)
      let flt_name = "app_apply_flt_" ^ String.sub apply_name 15 (String.length apply_name - 15) in
      let measure hk w =
        let f = Js.Unsafe.meth_call c.x "handle" [| Js.Unsafe.inject hk |] in
        let n = (Js.Unsafe.meth_call c.x flt_name [| Js.Unsafe.inject f; Js.Unsafe.inject (Js.number_of_float w) |] : int) in
        Some (P37_paint.Paint.copy_out (mem ()) n) in
      (* a picture's key: its closure's own (the module's pic_key, 64 bits, as text) *)
      let key hk =
        let f = Js.Unsafe.meth_call c.x "handle" [| Js.Unsafe.inject hk |] in
        (try Js.to_string (Js.Unsafe.meth_call (Js.Unsafe.meth_call c.x "pic_key" [| Js.Unsafe.inject f |]) "toString" [| Js.Unsafe.inject 36 |])
         with _ -> failwith "a picture's function captured a value of a generic type: its key cannot be made (capture it at a known type)") in
      timed "paint" (fun () -> P37_paint.Paint.paint_bytes ~kinds ~layer ~measure ~key canvas w h b 24);
      true
    end

let rec draw () =
  match !current with
  | None -> ()
  | Some ses ->
    let t0 = now () in
    let stage = by_id "stage" in
    (try
       let painted = match !compiled with Some c -> paint_compiled_bytes c stage | None -> false in
       if not painted then begin
         let v = timed "view" (fun () -> view_of ses) in
         let n = timed "node" (fun () -> H.node v) in
         timed "dom" (fun () -> patch_kids dispatch (stage :> Dom.node Js.t) [ n ])
       end
     with e -> clear stage; Dom.appendChild stage (text ("the view failed: " ^ Printexc.to_string e)));
    timed "info" (fun () ->
      (* only while the person has the model open: showing a large model
         every frame cost more than the frame *)
      let box = by_id "model-box" in
      if Js.to_bool (Js.Unsafe.get box "open") then
      let info = by_id "model" in
      clear info;
      Dom.appendChild info (text (Printf.sprintf "%s · %d message(s)%s\n\nmodel: %s" ses.path ses.steps
        (if ses.last = "" then "" else "\n" ^ ses.last) (if !compiled <> None then "(in the compiled module)" else short ses.model))));
    timed "subs" (fun () -> subscribe ses);
    psample "frame" (now () -. t0)

(* apply a message; a message that cannot be computed, or an update that
   reaches a hole, leaves the model as it was and says why *)
and dispatch (msg : unit -> S.Value.t) =
  match !current with
  | None -> ()
  | Some ses ->
    (try
       let m = msg () in
       match timed "step" (fun () ->
           match !compiled, S.Wasmview.foreign m with
           | Some c, Some fo -> ignore (Js.Unsafe.meth_call c.x "app_update" [| Js.Unsafe.inject (Obj.magic fo.r : Js.Unsafe.any) |]); ses.model
           | Some _, None -> S.Value.Indet "not a message of the compiled app"
           | None, _ -> H.step st ses.app ses.model m) with
       | S.Value.Indet why -> ses.last <- "the update did not finish: " ^ why
       | next -> ses.model <- next; ses.steps <- ses.steps + 1; ses.last <- "last message: " ^ short m
     with e -> ses.last <- "the message failed: " ^ Printexc.to_string e);
    if !paused then draw () else dirty := true

(* the app's subscriptions, renewed only when they change: renewing them on
   every message restarted a tick's interval each time it fired (and on every
   key), and replaced the key handler under a key being held *)
and subscribe ses =
  let subs =
    try
      (match !compiled with
       | Some c -> ignore (Js.Unsafe.meth_call c.x "app_subs" [||]); H.subs_of_values (H.list (wasm_decode c c.subs_ty))
       | None -> H.subs st ses.app ses.model)
    with _ -> [] in
  let k =
    String.concat ";"
      (List.map (function H.Every (ms, msg) -> string_of_int ms ^ ":" ^ S.Value.show msg | H.Keys _ -> "keys" | H.KeyUps _ -> "keyups" | H.Frame _ -> "frame") subs)
  in
  keys_fn := List.fold_left (fun acc s -> match s with H.Keys f -> Some f | _ -> acc) None subs;
  keyups_fn := List.fold_left (fun acc s -> match s with H.KeyUps f -> Some f | _ -> acc) None subs;
  frame_fn := List.fold_left (fun acc s -> match s with H.Frame f -> Some f | _ -> acc) None subs;
  if k <> !sub_key then begin
    sub_key := k;
    let t = now () in
    (* the first timer's firings are what a recorded "tick N" counts *)
    timers :=
      List.concat
        (List.mapi
           (fun i -> function
             | H.Every (ms, msg) -> [ { ms = float_of_int (max ms 1); msg; first = i = 0; due = t +. float_of_int (max ms 1) } ]
             | _ -> [])
           (List.filter (function H.Every _ -> true | _ -> false) subs))
  end

let fire (tm : timer) =
  if tm.first then begin
    counts.ticks <- counts.ticks + 1;
    record (RTick 1);
    if !paused then decr allowance
  end;
  dispatch (fun () -> tm.msg)

let rec frame _ =
  let t = now () in
  List.iter
    (fun tm ->
      let n = ref 0 in
      (* a timer of a display frame or less fires once a frame *)
      let slack = if tm.ms <= 17. then tm.ms *. 0.5 else 0. in
      while tm.due -. slack <= t && !n < 4 && ((not !paused) || (tm.first && !allowance > 0)) do
        fire tm; incr n; tm.due <- tm.due +. tm.ms
      done;
      if tm.due < t -. 4. *. tm.ms then tm.due <- t +. tm.ms)
    !timers;
  (match !frame_fn with
   | Some f when not !paused -> dispatch (fun () -> apply_fn f (S.Value.Float t))
   | _ -> ());
  if !dirty then begin
    dirty := false;
    draw ();
    Queue.push t drawn_at;
    while (not (Queue.is_empty drawn_at)) && Queue.peek drawn_at < t -. 1000. do ignore (Queue.pop drawn_at) done
  end;
  ignore (Js.Unsafe.meth_call Js.Unsafe.global "requestAnimationFrame" [| Js.Unsafe.inject (Js.wrap_callback frame) |])

let () = frame 0.

(* the page's frame meter (the header's #fps): pictures drawn in the last
   second, and the median time a frame took to compute and draw *)
let () =
  ignore
    (Dom_html.window##setInterval
       (Js.wrap_callback (fun () ->
            Js.Opt.iter (doc##getElementById (str "fps")) (fun e ->
                let a, n = Hashtbl.find perf_tbl "frame" in
                let k = min !n 600 in
                let recent = Array.init (min k 60) (fun i -> a.((!n - 1 - i + 6000) mod 600)) in
                Array.sort compare recent;
                let med = if Array.length recent = 0 then 0. else recent.(Array.length recent / 2) in
                e##.textContent := Js.some (str (Printf.sprintf "%d fps · %.1f ms a frame" (Queue.length drawn_at) med)))))
       500.)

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
          else begin
            counts.keys <- counts.keys + 1;
            record (RGesture ("key " ^ key));
            dispatch (fun () -> apply_fn f (S.Value.Text key));
            Js._false
          end)

let () =
  Dom_html.window##.onkeyup :=
    Dom_html.handler (fun ev ->
        match !keyups_fn with
        | None -> Js._true
        | Some f ->
          let key = Js.Optdef.case ev##.key (fun () -> "") Js.to_string in
          let tag = Js.Opt.case ev##.target (fun () -> "") (fun t -> String.lowercase_ascii (Js.to_string t##.tagName)) in
          if List.mem tag [ "input"; "textarea"; "select" ] then Js._true
          else (dispatch (fun () -> apply_fn f (S.Value.Text key)); Js._false))

let start path th =
  match H.load st th with
  | Ok app ->
    (* a new app starts from an empty stage and its own subscriptions *)
    clear (by_id "stage");
    sub_key := "\000";
    recorded := [];
    counts.clicks <- 0; counts.inputs <- 0; counts.keys <- 0; counts.ticks <- 0;
    P37_paint.Paint.clear_layers ();
    compiled := (try load_compiled path th with e -> compiled_note := "did not load: " ^ Printexc.to_string e; None);
    current := Some { app; path; model = app.H.init; steps = 0; last = (if !compiled <> None then "compiled to WebAssembly" else "") };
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

(* ---- p37, after phase 12: for the browser driver (p37 use --browser) ------------- *)

(* window.p37: what the driver reads (the view as Use shows it, the model,
   what reached the app) and how it asks what a gesture means; everything it
   does to the app it does with real mouse and key events *)
let install_api (start_path : string -> bool) =
  let wrap0 f = Js.Unsafe.inject (Js.wrap_callback (fun () -> f ())) in
  let view_text () =
    match !current with
    | Some ses -> S.Use.show (H.node (view_of ses))
    | None -> ""
  in
  let resolve g =
    let o kvs = Js.Unsafe.obj (Array.of_list (List.map (fun (k, v) -> (k, v)) kvs)) in
    let s x = Js.Unsafe.inject (str x) and n x = Js.Unsafe.inject x in
    match !current with
    | None -> o [ ("op", s "bad"); ("error", s "no app is running") ]
    | Some ses ->
      (match S.Use.resolve st ses.app ses.model (Js.to_string g) with
       | S.Use.AShow -> o [ ("op", s "show") ]
       | S.Use.AModel -> o [ ("op", s "model") ]
       | S.Use.AExpect (yes, t) -> o [ ("op", s (if yes then "expect" else "expect-no")); ("text", s t) ]
       | S.Use.AClick (i, _) -> o [ ("op", s "click"); ("index", n i) ]
       | S.Use.AType (i, t, _) -> o [ ("op", s "type"); ("index", n i); ("text", s t) ]
       | S.Use.AKey (k, _) -> o [ ("op", s "key"); ("text", s k) ]
       | S.Use.ATick (k, _) -> o [ ("op", s "tick"); ("n", n k) ]
       | S.Use.ABad why -> o [ ("op", s "bad"); ("error", s why) ])
  in
  let api =
    Js.Unsafe.obj
      [| ("ready", Js.Unsafe.inject Js._true);
         ("perf", wrap0 (fun () -> str (perf_json ())));
         (* pictures painted afresh so far (a kept picture's key not found), and how many are kept *)
         ("pictures", wrap0 (fun () -> str (Printf.sprintf "{\"painted\":%d,\"kept\":%d}" !P37_paint.Paint.layer_misses (Hashtbl.length P37_paint.Paint.layers))));
         ("compiled", wrap0 (fun () -> str !compiled_note));
         ("start", Js.Unsafe.inject (Js.wrap_callback (fun p -> Js.bool (start_path (Js.to_string p)))));
         ("show", wrap0 (fun () -> str (view_text ())));
         ("model", wrap0 (fun () -> str (match !current with Some ses -> S.Value.show ses.model | None -> "")));
         ("last", wrap0 (fun () -> str (match !current with Some ses -> ses.last | None -> "")));
         ("resolve", Js.Unsafe.inject (Js.wrap_callback resolve));
         ("pause", Js.Unsafe.inject (Js.wrap_callback (fun b -> paused := Js.to_bool b; allowance := 0)));
         ("allow", Js.Unsafe.inject (Js.wrap_callback (fun n -> allowance := !allowance + n)));
         ("buttons", wrap0 (fun () -> Js.array (Array.of_list (controls_on_page "button"))));
         ("boxes", wrap0 (fun () -> Js.array (Array.of_list (controls_on_page "box"))));
         ("counts", wrap0 (fun () ->
              Js.Unsafe.obj [| ("clicks", Js.Unsafe.inject counts.clicks); ("inputs", Js.Unsafe.inject counts.inputs);
                               ("keys", Js.Unsafe.inject counts.keys); ("ticks", Js.Unsafe.inject counts.ticks) |]));
         ("gestures", wrap0 (fun () -> Js.array (Array.of_list (List.map str (gestures ()))))) |]
  in
  Js.Unsafe.set Js.Unsafe.global "p37" api

(* ---- p37, after phase 12: a person reports a problem ----------------------------- *)

(* the report: the person's note and the session as gestures, from the app's
   init, so whoever fixes it can replay exactly what they did. Served by
   scripts/play-serve.py, the page posts it and the server files a bug on the
   board (p37 board report); opened from disk, it is saved as a file to file
   with that command. *)
let json_str s =
  let b = Buffer.create (String.length s + 2) in
  Buffer.add_char b '"';
  String.iter
    (fun c ->
      match c with
      | '"' -> Buffer.add_string b "\\\""
      | '\\' -> Buffer.add_string b "\\\\"
      | '\n' -> Buffer.add_string b "\\n"
      | '\r' -> Buffer.add_string b "\\r"
      | '\t' -> Buffer.add_string b "\\t"
      | c when Char.code c < 0x20 -> Buffer.add_string b (Printf.sprintf "\\u%04x" (Char.code c))
      | c -> Buffer.add_char b c)
    s;
  Buffer.add_char b '"';
  Buffer.contents b

let install_report () =
  let panel = by_id "report-panel" and steps = by_id "report-steps" and status = by_id "report-status" in
  let note () = Js.to_string (Js.Unsafe.get (by_id "report-note") "value") in
  (* a problem (a bug, with the replay) or an improvement (a request to the
     package's maintainer; what the person did is kept for context) *)
  let request () = Js.to_bool (Js.Unsafe.get (by_id "kind-request") "checked") in
  let kind_changed () =
    let help = by_id "report-help" and box = by_id "report-note" in
    clear help;
    if request () then begin
      Dom.appendChild help (text "— what you would like, and why; it goes to the package's maintainer, who decides how");
      set box "placeholder" "What would make this better, and why?"
    end else begin
      Dom.appendChild help (text "— your note and what you did since the app started, replayable by whoever fixes it");
      set box "placeholder" "What went wrong, and what did you expect?"
    end
  in
  List.iter (fun id -> Js.Unsafe.set (by_id id) "onchange" (Dom_html.handler (fun _ -> kind_changed (); Js._true))) [ "kind-problem"; "kind-request" ];
  let shown = ref false in
  let refresh () =
    clear steps;
    let gs = gestures () in
    Dom.appendChild steps
      (text (if gs = [] then "(nothing yet: the report replays the app from its start)" else String.concat "\n" gs))
  in
  let toggle on =
    shown := on;
    panel##.style##.display := str (if on then "block" else "none");
    if on then (clear status; refresh ())
  in
  (by_id "report")##.onclick := Dom_html.handler (fun _ -> toggle (not !shown); Js._false);
  (by_id "report-cancel")##.onclick := Dom_html.handler (fun _ -> toggle false; Js._false);
  (by_id "report-file")##.onclick :=
    Dom_html.handler (fun _ ->
        (match !current with
         | None -> ()
         | Some ses ->
           let body =
             Printf.sprintf "{\"kind\": %s, \"party\": %s, \"head\": %s, \"app\": %s, \"note\": %s, \"steps\": [%s]}\n"
               (json_str (if request () then "request" else "problem")) (json_str name)
               (json_str head) (json_str ses.path) (json_str (note ()))
               (String.concat ", " (List.map json_str (gestures ())))
           in
           let say m = clear status; Dom.appendChild status (text m) in
           let proto = Js.to_string Js.Unsafe.global##.location##.protocol in
           if note () = "" then say (if request () then "say what you would like first" else "say what went wrong (and what you expected) first")
           else if proto = "http:" || proto = "https:" then begin
             say "filing…";
             let x = Js.Unsafe.new_obj Js.Unsafe.global##._XMLHttpRequest [||] in
             ignore (Js.Unsafe.meth_call x "open" [| Js.Unsafe.inject (str "POST"); Js.Unsafe.inject (str "report") |]);
             Js.Unsafe.set x "onload"
               (Js.wrap_callback (fun () -> say (Js.to_string (Js.Unsafe.get x "responseText"))));
             Js.Unsafe.set x "onerror" (Js.wrap_callback (fun () -> say "could not reach the server"));
             ignore (Js.Unsafe.meth_call x "send" [| Js.Unsafe.inject (str body) |])
           end
           else begin
             let blob = Js.Unsafe.new_obj Js.Unsafe.global##._Blob
                 [| Js.Unsafe.inject (Js.array [| str body |]); Js.Unsafe.inject (Js.Unsafe.obj [| ("type", Js.Unsafe.inject (str "application/json")) |]) |] in
             let a = el "a" in
             set a "href" (Js.to_string (Js.Unsafe.meth_call Js.Unsafe.global##._URL "createObjectURL" [| Js.Unsafe.inject blob |]));
             set a "download" "p37-report.json";
             Dom.appendChild doc##.body a;
             ignore (Js.Unsafe.meth_call a "click" [||]);
             ignore (doc##.body##removeChild (a :> Dom.node Js.t));
             say ("saved p37-report.json. File it as a bug with: ARBOR_BOARD=<board> p37 -C <" ^ name
                  ^ "'s checkout> board report p37-report.json (or serve this page with scripts/play-serve.py, which files it for you)")
           end);
        Js._false);
  (* keep the steps current while the panel is open *)
  ignore (Dom_html.window##setInterval (Js.wrap_callback (fun () -> if !shown then refresh ())) 500.)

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
  let want = Js.to_string (Js.decodeURIComponent (str want)) in
  (match List.assoc_opt want all with
   | Some _ -> Js.Unsafe.set pick "value" (str want)
   | None -> ());
  if all = [] then Dom.appendChild (by_id "stage") (text "no apps at this party's head") else choose ();
  install_api (fun p -> match List.assoc_opt p all with Some th -> Js.Unsafe.set pick "value" (str p); start p th; true | None -> false);
  install_report ()
