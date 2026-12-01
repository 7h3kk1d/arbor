(* gnome-dig: a painting is a list of canvas-2D commands (Host.draw). Run them
   in order on a canvas element's context, from a clean state: the canvas is
   sized to its painting (times the device's pixel ratio, so lines stay
   sharp), cleared, and its state reset every frame. *)

open Js_of_ocaml
module H = P37_substrate.Host

let str = Js.string
let f x = Js.Unsafe.inject (Js.number_of_float x)
let s x = Js.Unsafe.inject (str x)
let call ctx m args = ignore (Js.Unsafe.meth_call ctx m args)
let setp ctx k v = Js.Unsafe.set ctx k v

let gradient ctx make args stops =
  let g = Js.Unsafe.meth_call ctx make args in
  List.iter (fun (at, c) -> call g "addColorStop" [| f (Float.min 1. (Float.max 0. at)); s c |]) stops;
  g

(* the layers painted so far, by key: an offscreen canvas each, and when it
   was last used. At 64 the least recently used goes (emptying them all
   repainted a level's static layers every few dozen new keys). *)
let layers : (string, Dom_html.element Js.t * int ref) Hashtbl.t = Hashtbl.create 16
let layer_misses = ref 0
let clock = ref 0
let clear_layers () = Hashtbl.reset layers
let evict_one () =
  let oldest = Hashtbl.fold (fun k (_, u) acc -> match acc with Some (_, v) when v <= !u -> acc | _ -> Some (k, !u)) layers None in
  Option.iter (fun (k, _) -> Hashtbl.remove layers k) oldest

let ratio () =
  let r = Js.Unsafe.get Js.Unsafe.global "devicePixelRatio" in
  if Js.Optdef.test r then Float.max 1. (Js.float_of_number r) else 1.

(* [resolve f] computes a layer's commands from its function (on the VM);
   None when it could not, and then nothing is kept *)
let rec run ~resolve ctx (d : H.draw) =
  let run = run ~resolve in
  match d with
  | H.DFill c -> setp ctx "fillStyle" (str c)
  | H.DStroke c -> setp ctx "strokeStyle" (str c)
  | H.DLineWidth w -> setp ctx "lineWidth" (Js.number_of_float w)
  | H.DAlpha a -> setp ctx "globalAlpha" (Js.number_of_float a)
  | H.DFont t -> setp ctx "font" (str t)
  | H.DCap t -> setp ctx "lineCap" (str t)
  | H.DJoin t -> setp ctx "lineJoin" (str t)
  | H.DBlend t -> setp ctx "globalCompositeOperation" (str t)
  | H.DSave -> call ctx "save" [||]
  | H.DRestore -> call ctx "restore" [||]
  | H.DTranslate (x, y) -> call ctx "translate" [| f x; f y |]
  | H.DRotate a -> call ctx "rotate" [| f a |]
  | H.DScale (x, y) -> call ctx "scale" [| f x; f y |]
  | H.DBegin -> call ctx "beginPath" [||]
  | H.DMoveTo (x, y) -> call ctx "moveTo" [| f x; f y |]
  | H.DLineTo (x, y) -> call ctx "lineTo" [| f x; f y |]
  | H.DQuadTo (a, b, c, d) -> call ctx "quadraticCurveTo" [| f a; f b; f c; f d |]
  | H.DBezierTo (a, b, c, d, e, g) -> call ctx "bezierCurveTo" [| f a; f b; f c; f d; f e; f g |]
  | H.DArc (x, y, r, a0, a1) -> call ctx "arc" [| f x; f y; f (Float.abs r); f a0; f a1 |]
  | H.DEllipse (x, y, rx, ry, rot, a0, a1) ->
    call ctx "ellipse" [| f x; f y; f (Float.abs rx); f (Float.abs ry); f rot; f a0; f a1 |]
  | H.DRectPath (x, y, w, h) -> call ctx "rect" [| f x; f y; f w; f h |]
  | H.DClose -> call ctx "closePath" [||]
  | H.DFillPath -> call ctx "fill" [||]
  | H.DStrokePath -> call ctx "stroke" [||]
  | H.DClip -> call ctx "clip" [||]
  | H.DFillRect (x, y, w, h) -> call ctx "fillRect" [| f x; f y; f w; f h |]
  | H.DStrokeRect (x, y, w, h) -> call ctx "strokeRect" [| f x; f y; f w; f h |]
  | H.DFillText (t, x, y) -> call ctx "fillText" [| s t; f x; f y |]
  | H.DLinear (x0, y0, x1, y1, stops) ->
    setp ctx "fillStyle" (gradient ctx "createLinearGradient" [| f x0; f y0; f x1; f y1 |] stops)
  | H.DRadial (x0, y0, r0, x1, y1, r1, stops) ->
    setp ctx "fillStyle"
      (gradient ctx "createRadialGradient" [| f x0; f y0; f (Float.abs r0); f x1; f y1; f (Float.abs r1) |] stops)
  | H.DGroup ds ->
    call ctx "save" [||];
    List.iter (run ctx) ds;
    call ctx "restore" [||]
  | H.DLayer (key, w, h, fn) ->
    incr clock;
    let img =
      match Hashtbl.find_opt layers key with
      | Some (c, used) -> used := !clock; Some c
      | None ->
        incr layer_misses;
        (match resolve fn with
         | None -> None
         | Some ds ->
        if Hashtbl.length layers >= 64 then evict_one ();
        let r = ratio () in
        let c = Dom_html.createCanvas Dom_html.document in
        c##.width := int_of_float (Float.ceil (w *. r));
        c##.height := int_of_float (Float.ceil (h *. r));
        let lc = Js.Unsafe.meth_call c "getContext" [| s "2d" |] in
        call lc "setTransform" [| f r; f 0.; f 0.; f r; f 0.; f 0. |];
        List.iter (run lc) ds;
        let c = (c :> Dom_html.element Js.t) in
        Hashtbl.replace layers key (c, ref !clock);
        Some c)
    in
    Option.iter (fun img -> call ctx "drawImage" [| Js.Unsafe.inject img; f 0.; f 0.; f w; f h |]) img

(* paint [ds] on [canvas] (an HTMLCanvasElement), a [w] x [h] picture *)
let paint ~resolve (canvas : Dom_html.element Js.t) w h (ds : H.draw list) =
  let r = ratio () in
  let pw = int_of_float (Float.round (float_of_int w *. r)) and ph = int_of_float (Float.round (float_of_int h *. r)) in
  if Js.Unsafe.get canvas "width" <> pw then Js.Unsafe.set canvas "width" pw;
  if Js.Unsafe.get canvas "height" <> ph then Js.Unsafe.set canvas "height" ph;
  let style = canvas##.style in
  let want_w = string_of_int w ^ "px" and want_h = string_of_int h ^ "px" in
  if Js.to_string style##.width <> want_w then style##.width := str want_w;
  if Js.to_string style##.height <> want_h then style##.height := str want_h;
  let ctx = Js.Unsafe.meth_call canvas "getContext" [| s "2d" |] in
  (* a clean state every frame: whatever the last painting left set *)
  call ctx "setTransform" [| f r; f 0.; f 0.; f r; f 0.; f 0. |];
  setp ctx "globalAlpha" (Js.number_of_float 1.);
  setp ctx "globalCompositeOperation" (str "source-over");
  call ctx "clearRect" [| f 0.; f 0.; f (float_of_int w); f (float_of_int h) |];
  setp ctx "fillStyle" (str "#000");
  setp ctx "strokeStyle" (str "#000");
  setp ctx "lineWidth" (Js.number_of_float 1.);
  setp ctx "font" (str "12px system-ui, sans-serif");
  call ctx "save" [||];
  List.iter (run ~resolve ctx) ds;
  call ctx "restore" [||]
