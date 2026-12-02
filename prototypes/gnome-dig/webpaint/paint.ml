(* gnome-dig: a painting is a list of canvas-2D commands (Host.draw). Run them
   in order on a canvas element's context, from a clean state: the canvas is
   sized to its painting (times the device's pixel ratio, so lines stay
   sharp), cleared, and its state reset every frame. *)

open Js_of_ocaml
module H = P37_substrate.Host

let str = Js.string
let f x = Js.Unsafe.inject (Js.number_of_float x)
let s x = Js.Unsafe.inject (str x)
(* (each call below is written out, its method's name and its arguments literal, so js_of_ocaml makes it a direct call: through a
   helper it was a generic call by name, a lookup each time) *)
let call ctx m args = ignore (Js.Unsafe.meth_call ctx m args)
let setp ctx k v = Js.Unsafe.set ctx k v

let gradient ctx make args stops =
  let g = Js.Unsafe.meth_call ctx make args in
  List.iter (fun (at, c) -> call g "addColorStop" [| f (Float.min 1. (Float.max 0. at)); s c |]) stops;
  g

(* the layers painted so far, by key: an offscreen canvas each, its pixels, and when it was last used. The least recently used go while
   more than 300 are kept or their pixels pass 88 million (the page's own budgets for its pictures: 48 million whole, 40 million in
   strips; a count alone let a tall tree's strips push the level's other pictures out every frame) *)
let layers : (string, Dom_html.element Js.t * int ref) Hashtbl.t = Hashtbl.create 64
let layer_px : (string, int) Hashtbl.t = Hashtbl.create 64
let total_px = ref 0
let layer_misses = ref 0
let clock = ref 0
let clear_layers () = Hashtbl.reset layers; Hashtbl.reset layer_px; total_px := 0
let evict_one () =
  let oldest = Hashtbl.fold (fun k (_, u) acc -> match acc with Some (_, v) when v <= !u -> acc | _ -> Some (k, !u)) layers None in
  Option.iter (fun (k, _) ->
      Hashtbl.remove layers k;
      (match Hashtbl.find_opt layer_px k with Some p -> total_px := !total_px - p; Hashtbl.remove layer_px k | None -> ())) oldest

let ratio () =
  let r = Js.Unsafe.get Js.Unsafe.global "devicePixelRatio" in
  if Js.Optdef.test r then Float.max 1. (Js.float_of_number r) else 1.

(* an image of pixels (Pixels): put into an offscreen canvas of its size (one kept, grown as needed), then drawn scaled into its
   rectangle, smoothed as the context says (Smooth): the page's putImageData then drawImage. [px k] is the k-th pixel, 0xRRGGBBAA *)
let pixel_canvas : (Dom_html.canvasElement Js.t * Js.Unsafe.any) option ref = ref None
let draw_pixels ctx x y w h sw sh (px : int -> int) =
  if sw > 0 && sh > 0 then begin
    let cv, pc =
      match !pixel_canvas with
      | Some (cv, pc) when cv##.width >= sw && cv##.height >= sh -> cv, pc
      | _ ->
        let cv = Dom_html.createCanvas Dom_html.document in
        cv##.width := max sw (match !pixel_canvas with Some (c, _) -> c##.width | None -> 0);
        cv##.height := max sh (match !pixel_canvas with Some (c, _) -> c##.height | None -> 0);
        let pc = Js.Unsafe.meth_call cv "getContext" [| s "2d" |] in
        pixel_canvas := Some (cv, pc); cv, pc in
    let img = Js.Unsafe.meth_call pc "createImageData" [| Js.Unsafe.inject sw; Js.Unsafe.inject sh |] in
    let d = Js.Unsafe.get img "data" in
    for k = 0 to sw * sh - 1 do
      let v = px k in
      Js.Unsafe.set d (4 * k) ((v lsr 24) land 255); Js.Unsafe.set d (4 * k + 1) ((v lsr 16) land 255);
      Js.Unsafe.set d (4 * k + 2) ((v lsr 8) land 255); Js.Unsafe.set d (4 * k + 3) (v land 255)
    done;
    ignore (Js.Unsafe.meth_call pc "putImageData" [| Js.Unsafe.inject img; f 0.; f 0. |]);
    ignore (Js.Unsafe.meth_call ctx "drawImage" [| Js.Unsafe.inject cv; f 0.; f 0.; Js.Unsafe.inject sw; Js.Unsafe.inject sh; f x; f y; f w; f h |])
  end

(* the kept picture of layer [key] ([w] x [h]), painted by [fill] on a miss; None when [fill] could not *)
let layer_image key w h (fill : Js.Unsafe.any -> bool) =
  incr clock;
  match Hashtbl.find_opt layers key with
  | Some (c, used) -> used := !clock; Some c
  | None ->
    incr layer_misses;
    let r = ratio () in
    let c = Dom_html.createCanvas Dom_html.document in
    c##.width := int_of_float (Float.ceil (w *. r));
    c##.height := int_of_float (Float.ceil (h *. r));
    let lc = Js.Unsafe.meth_call c "getContext" [| s "2d" |] in
    call lc "setTransform" [| f r; f 0.; f 0.; f r; f 0.; f 0. |];
    if not (fill lc) then None
    else begin
      let px = c##.width * c##.height in
      while Hashtbl.length layers > 0 && (Hashtbl.length layers >= 300 || !total_px + px > 88_000_000) do evict_one () done;
      let c = (c :> Dom_html.element Js.t) in
      Hashtbl.replace layers key (c, ref !clock);
      Hashtbl.replace layer_px key px; total_px := !total_px + px;
      Some c
    end

(* the part sx sy sw sh of a layer's picture (in its own units) into dx dy dw dh *)
let blit ctx img sx sy sw sh dx dy dw dh =
  let r = ratio () in
  ignore (Js.Unsafe.meth_call ctx "drawImage"
            [| Js.Unsafe.inject img; f (sx *. r); f (sy *. r); f (sw *. r); f (sh *. r); f dx; f dy; f dw; f dh |])

(* the HUD's text laid out as the host measures it (Host's Panel): the cursor a panel leaves below it, for the next
   (Below); text as JavaScript strings throughout, so a piece is split, joined and measured as the page does *)
let cursor = ref 0.
let measure ctx (t : Js.js_string Js.t) : float =
  Js.float_of_number (Js.Unsafe.get (Js.Unsafe.meth_call ctx "measureText" [| Js.Unsafe.inject t |]) "width")
(* (Host's Measure) a text's width in a font, the context's own font set back after *)
let measure_in ctx (font : Js.js_string Js.t) (t : Js.js_string Js.t) : float =
  let old = Js.Unsafe.get ctx "font" in
  Js.Unsafe.set ctx "font" font; let w = measure ctx t in Js.Unsafe.set ctx "font" old; w
let panel ctx (pieces : Js.js_string Js.t list) (joiner : Js.js_string Js.t) (split : Js.js_string Js.t) room maxw k x y textx pilll pillw center radius lineh padh textdy gap
    (pillfill : Js.js_string Js.t) (fill : Js.js_string Js.t) =
  let top = if y >= 0. then y else !cursor in
  let w t = measure ctx t in
  let cat a b = (a##concat b : Js.js_string Js.t) in
  let tail = (Js.Unsafe.meth_call split "trimEnd" [||] : Js.js_string Js.t) in
  let parts = List.concat_map (fun p ->
      if split##.length > 0 && w p > room then
        (let xs = Array.to_list (Js.to_array (Js.str_array (p##split split))) in
         let n = List.length xs in List.mapi (fun j x -> if j < n - 1 then cat x tail else x) xs)
      else [ p ]) pieces in
  let lines = List.rev (List.fold_left (fun acc p ->
      match acc with last :: rest when w (cat (cat last joiner) p) <= room -> cat (cat last joiner) p :: rest | _ -> p :: acc) [] parts) in
  let lines = if lines = [] then [ Js.string "" ] else lines in
  let n = float_of_int (List.length lines) in
  let tw0 = List.fold_left (fun m l -> Float.max m (w l)) neg_infinity lines in
  let tw = if maxw > 0. then Float.min maxw tw0 else tw0 in
  setp ctx "fillStyle" pillfill;
  call ctx "beginPath" [||];
  call ctx "roundRect" [| f (if center then x -. tw /. 2. -. pilll else x); f top; f (tw +. pillw); f ((padh +. lineh *. n) *. k); f radius |];
  call ctx "fill" [||];
  setp ctx "fillStyle" fill;
  List.iteri (fun j l -> call ctx "fillText" [| Js.Unsafe.inject l; f (if center then x else textx); f (top +. (textdy +. lineh *. float_of_int j) *. k) |]) lines;
  cursor := top +. (padh +. gap +. lineh *. n) *. k
(* the page's setLineDash([a, b]); both 0, setLineDash([]) *)
let set_dash ctx a b =
  let segs = if a = 0. && b = 0. then Js.array [||] else Js.array [| Js.number_of_float a; Js.number_of_float b |] in
  ignore (Js.Unsafe.meth_call ctx "setLineDash" [| Js.Unsafe.inject segs |])

(* a rounded rectangle's path, its own radius at each corner: the page's roundRect(x, y, w, h, [tl, tr, br, bl]) *)
let round_rect_r ctx x y w h a b c d =
  let radii = Js.array [| Js.number_of_float a; Js.number_of_float b; Js.number_of_float c; Js.number_of_float d |] in
  ignore (Js.Unsafe.meth_call ctx "roundRect" [| f x; f y; f w; f h; Js.Unsafe.inject radii |])

(* a box round text as the current font measures it: roundRect(x - tw/2 - pl, y, tw + ew, h, r) *)
let text_box ctx t x y pl ew h r =
  let tw = Js.float_of_number (Js.Unsafe.get (Js.Unsafe.meth_call ctx "measureText" [| Js.Unsafe.inject t |]) "width") in
  ignore (Js.Unsafe.meth_call ctx "roundRect" [| f (x -. tw /. 2. -. pl); f y; f (tw +. ew); f h; f r |])

(* a picture function's key on the VM: its code's hash, which function, and what it captured, as text, digested
   (an array by its contents' digest: the VM's arrays are not told apart by which they are) *)
module V = P37_substrate.Value
let value_key (v : V.t) : string =
  let b = Buffer.create 64 in
  let add c x = Buffer.add_char b c; Buffer.add_string b x; Buffer.add_char b ';' in
  let rec go (v : V.t) = match v with
    | V.Nat n -> add 'n' (string_of_int n)
    | V.Float x -> add 'f' (Int64.to_string (Int64.bits_of_float x))
    | V.Bool x -> add 'b' (if x then "1" else "0")
    | V.Text t -> add 't' (string_of_int (String.length t)); Buffer.add_string b t
    | V.List l -> Buffer.add_char b '['; List.iter go l; Buffer.add_char b ']'
    | V.Record fs -> Buffer.add_char b '{'; List.iter (fun (l, x) -> add 'l' l; go x) fs; Buffer.add_char b '}'
    | V.Inj (l, x) -> add 'i' l; go x
    | V.Closure c -> add 'c' c.code; add 'k' (string_of_int c.fn); add 's' (if c.self then "1" else "0"); Array.iter go c.env
    | V.Ints a -> add 'I' (string_of_int (P37_substrate.Parr.length a) ^ ":" ^ P37_substrate.Parr.digest_ints a)
    | V.Floats a -> add 'F' (string_of_int (P37_substrate.Parr.length a) ^ ":" ^ P37_substrate.Parr.digest_floats a)
    | _ -> add '?' "" in
  go v; Digest.to_hex (Digest.string (Buffer.contents b))

(* [resolve f x] computes a layer's commands from its function (on the VM), applied to {} (a layer) or to a width (a measure);
   None when it could not, and then nothing is kept (or drawn) *)
let rec run ~resolve ctx (d : H.draw) =
  let run = run ~resolve in
  match d with
  | H.DFill c -> Js.Unsafe.set ctx "fillStyle" (str c)
  | H.DStroke c -> Js.Unsafe.set ctx "strokeStyle" (str c)
  | H.DLineWidth w -> Js.Unsafe.set ctx "lineWidth" (Js.number_of_float w)
  | H.DAlpha a -> Js.Unsafe.set ctx "globalAlpha" (Js.number_of_float a)
  | H.DFont t -> Js.Unsafe.set ctx "font" (str t)
  | H.DCap t -> Js.Unsafe.set ctx "lineCap" (str t)
  | H.DJoin t -> Js.Unsafe.set ctx "lineJoin" (str t)
  | H.DBlend t -> Js.Unsafe.set ctx "globalCompositeOperation" (str t)
  | H.DSave -> ignore (Js.Unsafe.meth_call ctx "save" [||])
  | H.DRestore -> ignore (Js.Unsafe.meth_call ctx "restore" [||])
  | H.DTranslate (x, y) -> ignore (Js.Unsafe.meth_call ctx "translate" [| f x; f y |])
  | H.DRotate a -> ignore (Js.Unsafe.meth_call ctx "rotate" [| f a |])
  | H.DScale (x, y) -> ignore (Js.Unsafe.meth_call ctx "scale" [| f x; f y |])
  | H.DBegin -> ignore (Js.Unsafe.meth_call ctx "beginPath" [||])
  | H.DMoveTo (x, y) -> ignore (Js.Unsafe.meth_call ctx "moveTo" [| f x; f y |])
  | H.DLineTo (x, y) -> ignore (Js.Unsafe.meth_call ctx "lineTo" [| f x; f y |])
  | H.DQuadTo (a, b, c, d) -> ignore (Js.Unsafe.meth_call ctx "quadraticCurveTo" [| f a; f b; f c; f d |])
  | H.DBezierTo (a, b, c, d, e, g) -> ignore (Js.Unsafe.meth_call ctx "bezierCurveTo" [| f a; f b; f c; f d; f e; f g |])
  | H.DArc (x, y, r, a0, a1) -> ignore (Js.Unsafe.meth_call ctx "arc" [| f x; f y; f (Float.abs r); f a0; f a1 |])
  | H.DEllipse (x, y, rx, ry, rot, a0, a1) ->
    ignore (Js.Unsafe.meth_call ctx "ellipse" [| f x; f y; f (Float.abs rx); f (Float.abs ry); f rot; f a0; f a1 |])
  | H.DRectPath (x, y, w, h) -> ignore (Js.Unsafe.meth_call ctx "rect" [| f x; f y; f w; f h |])
  | H.DRoundRect (x, y, w, h, r) -> ignore (Js.Unsafe.meth_call ctx "roundRect" [| f x; f y; f w; f h; f r |])
  | H.DClose -> ignore (Js.Unsafe.meth_call ctx "closePath" [||])
  | H.DFillPath -> ignore (Js.Unsafe.meth_call ctx "fill" [||])
  | H.DStrokePath -> ignore (Js.Unsafe.meth_call ctx "stroke" [||])
  | H.DClip -> ignore (Js.Unsafe.meth_call ctx "clip" [||])
  | H.DFillRect (x, y, w, h) -> ignore (Js.Unsafe.meth_call ctx "fillRect" [| f x; f y; f w; f h |])
  | H.DStrokeRect (x, y, w, h) -> ignore (Js.Unsafe.meth_call ctx "strokeRect" [| f x; f y; f w; f h |])
  | H.DFillText (t, x, y) -> ignore (Js.Unsafe.meth_call ctx "fillText" [| s t; f x; f y |])
  | H.DLinear (x0, y0, x1, y1, stops) ->
    Js.Unsafe.set ctx "fillStyle" (gradient ctx "createLinearGradient" [| f x0; f y0; f x1; f y1 |] stops)
  | H.DRadial (x0, y0, r0, x1, y1, r1, stops) ->
    setp ctx "fillStyle"
      (gradient ctx "createRadialGradient" [| f x0; f y0; f (Float.abs r0); f x1; f y1; f (Float.abs r1) |] stops)
  | H.DGroup ds ->
    ignore (Js.Unsafe.meth_call ctx "save" [||]);
    List.iter (run ctx) ds;
    ignore (Js.Unsafe.meth_call ctx "restore" [||])
  | H.DSeq ds -> List.iter (run ctx) ds
  | H.DPixels (x, y, w, h, sw, sh, ps) -> let a = Array.of_list ps in draw_pixels ctx x y w h sw sh (fun k -> if k < Array.length a then a.(k) else 0)
  | H.DAlign t -> Js.Unsafe.set ctx "textAlign" (str t)
  | H.DRoundRectR (x, y, w, h, a, b, c, d) -> round_rect_r ctx x y w h a b c d
  | H.DPanel (ps, j, sp, room, mw, k, x, y, tx, pl, pw, c, rad, lh, ph, tdy, gap, pf, fl) ->
    panel ctx (List.map Js.string ps) (Js.string j) (Js.string sp) room mw k x y tx pl pw c rad lh ph tdy gap (Js.string pf) (Js.string fl)
  | H.DSmooth b -> Js.Unsafe.set ctx "imageSmoothingEnabled" (Js.bool b)
  | H.DDash (a, b) -> set_dash ctx a b
  | H.DStrokeText (t, x, y) -> ignore (Js.Unsafe.meth_call ctx "strokeText" [| s t; f x; f y |])
  | H.DIdentity -> call ctx "setTransform" [| f 1.; f 0.; f 0.; f 1.; f 0.; f 0. |]
  | H.DBelow ds ->
    call ctx "save" [||]; call ctx "translate" [| f 0.; f !cursor |]; List.iter (run ctx) ds; call ctx "restore" [||]
  | H.DArcBack (x, y, r, a0, a1) -> ignore (Js.Unsafe.meth_call ctx "arc" [| f x; f y; f (Float.abs r); f a0; f a1; Js.Unsafe.inject Js._true |])
  | H.DBaseline t -> Js.Unsafe.set ctx "textBaseline" (str t)
  | H.DTextBoxPath (t, x, y, pl, ew, h, r) -> text_box ctx (s t) x y pl ew h r
  | H.DLayer (w, h, fn) ->
    let img = layer_image (value_key fn) w h (fun lc -> match resolve fn (V.Record []) with None -> false | Some ds -> List.iter (run lc) ds; true) in
    Option.iter (fun img -> ignore (Js.Unsafe.meth_call ctx "drawImage" [| Js.Unsafe.inject img; f 0.; f 0.; f w; f h |])) img
  | H.DMeasure (ft, t, fn) ->
    (match resolve fn (V.Float (measure_in ctx (Js.string ft) (Js.string t))) with None -> () | Some ds -> List.iter (run ctx) ds)
  | H.DBlit (w, h, fn, sx, sy, sw, sh, dx, dy, dw, dh) ->
    let img = layer_image (value_key fn) w h (fun lc -> match resolve fn (V.Record []) with None -> false | Some ds -> List.iter (run lc) ds; true) in
    Option.iter (fun img -> blit ctx img sx sy sw sh dx dy dw dh) img

(* a canvas made ready for a frame: sized to its painting (times the device's pixel ratio), cleared, its state reset; its context *)
let prepare (canvas : Dom_html.element Js.t) w h =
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
  setp ctx "textAlign" (str "start");
  setp ctx "textBaseline" (str "alphabetic");
  cursor := 0.;
  setp ctx "imageSmoothingEnabled" (Js.bool true);
  ctx

(* paint [ds] on [canvas] (an HTMLCanvasElement), a [w] x [h] picture *)
let paint ~resolve (canvas : Dom_html.element Js.t) w h (ds : H.draw list) =
  let ctx = prepare canvas w h in
  call ctx "save" [||];
  List.iter (run ~resolve ctx) ds;
  call ctx "restore" [||]

(* ---- painting straight from a compiled app's bytes ----
   A compiled app's view comes out of its module as bytes (Towasm's bridge: a number a slot of 8 bytes; text its length, then its
   bytes, padded to 8; a list its count, then its elements; a declared type's value its constructor's place among the declaration's
   constructors, sorted by name, then its fields; a function, a handle). Decoding them into values, then into draws, then painting
   those, cost three times what painting them costs: so a painting is painted as its bytes are read, nothing made on the way.
   [kinds] says which draw each place stands for (made once from the declaration). *)
type kind = KFill | KStroke | KLineWidth | KAlpha | KFont | KCap | KJoin | KBlend | KSave | KRestore | KTranslate | KRotate | KScale
          | KBegin | KMoveTo | KLineTo | KQuadTo | KBezierTo | KArc | KEllipse | KRectPath | KRoundRect | KClose | KFillPath | KStrokePath
          | KClip | KFillRect | KStrokeRect | KFillText | KLinear | KRadial | KGroup | KSeq | KLayer | KPixels | KAlign | KBaseline | KTextBox | KBlit | KRoundRectR | KArcBack | KPanel | KBelow | KSmooth | KDash | KIdentity | KStrokeText | KMeasure | KOther
let kind_of_name = function
  | "Fill" -> KFill | "Stroke" -> KStroke | "LineWidth" -> KLineWidth | "Alpha" -> KAlpha | "Font" -> KFont | "Cap" -> KCap | "Join" -> KJoin
  | "Blend" -> KBlend | "Save" -> KSave | "Restore" -> KRestore | "Translate" -> KTranslate | "Rotate" -> KRotate | "Scale" -> KScale
  | "Begin" -> KBegin | "MoveTo" -> KMoveTo | "LineTo" -> KLineTo | "QuadTo" -> KQuadTo | "BezierTo" -> KBezierTo | "Arc" -> KArc
  | "Ellipse" -> KEllipse | "RectPath" -> KRectPath | "RoundRect" -> KRoundRect | "Close" -> KClose | "FillPath" -> KFillPath
  | "StrokePath" -> KStrokePath | "Clip" -> KClip | "FillRect" -> KFillRect | "StrokeRect" -> KStrokeRect | "FillText" -> KFillText
  | "LinearFill" -> KLinear | "RadialFill" -> KRadial | "Group" -> KGroup | "Seq" -> KSeq | "Layer" -> KLayer | "Pixels" -> KPixels
  | "Align" -> KAlign | "Baseline" -> KBaseline | "TextBoxPath" -> KTextBox | "Blit" -> KBlit | "RoundRectR" -> KRoundRectR | "ArcBack" -> KArcBack | "Panel" -> KPanel | "Below" -> KBelow | "Smooth" -> KSmooth | "Dash" -> KDash | "Identity" -> KIdentity | "StrokeText" -> KStrokeText | "Measure" -> KMeasure | _ -> KOther

(* the bytes of one write, copied out of the module's memory (a layer's own painting, asked for while these are read, writes over it) *)
type bytes_view = { f64 : Js.Unsafe.any; u8 : Js.Unsafe.any }
let copy_out (memory_buffer : Js.Unsafe.any) (len : int) : bytes_view =
  let src = Js.Unsafe.new_obj Js.Unsafe.global##._Uint8Array [| Js.Unsafe.inject memory_buffer; Js.Unsafe.inject 0; Js.Unsafe.inject len |] in
  let buf = Js.Unsafe.get (Js.Unsafe.meth_call src "slice" [||]) "buffer" in
  { f64 = Js.Unsafe.new_obj Js.Unsafe.global##._Float64Array [| Js.Unsafe.inject buf; Js.Unsafe.inject 0; Js.Unsafe.inject (len / 8) |];
    u8 = Js.Unsafe.new_obj Js.Unsafe.global##._Uint8Array [| Js.Unsafe.inject buf |] }
let num (b : bytes_view) off : float = Js.float_of_number (Js.Unsafe.get b.f64 (off lsr 3))
(* a text: plain ASCII read byte by byte; any other, as UTF-8 *)
let decoder = lazy (Js.Unsafe.new_obj Js.Unsafe.global##._TextDecoder [||])
(* (the bytes themselves handed to String.fromCharCode, not copied into an OCaml array and out again: a colour a draw, thousands a frame) *)
let from_codes : Js.Unsafe.any = Js.Unsafe.pure_js_expr "(function (a) { return String.fromCharCode.apply(null, a); })"
let text (b : bytes_view) off : Js.js_string Js.t * int =
  let n = int_of_float (num b off) and at = off + 8 in
  let rec ascii k = k >= n || ((Js.Unsafe.get b.u8 (at + k) : int) < 128 && ascii (k + 1)) in
  let t =
    if ascii 0 then (Js.Unsafe.fun_call from_codes [| Js.Unsafe.inject (Js.Unsafe.meth_call b.u8 "subarray" [| Js.Unsafe.inject at; Js.Unsafe.inject (at + n) |]) |] : Js.js_string Js.t)
    else Js.Unsafe.meth_call (Lazy.force decoder) "decode" [| Js.Unsafe.inject (Js.Unsafe.meth_call b.u8 "subarray" [| Js.Unsafe.inject at; Js.Unsafe.inject (at + n) |]) |] in
  (t, at + ((n + 7) land (lnot 7)))

(* paint the list of draws at [off] of [b]; the place after it. [layer h] gives a layer's own bytes (its draws, a list, at 0) *)
let rec run_bytes ~(kinds : kind array) ~(layer : int -> bytes_view option) ~(measure : int -> float -> bytes_view option) ~(key : int -> string) ctx (b : bytes_view) off : int =
  let n = int_of_float (num b off) in
  let rec each k off = if k >= n then off else each (k + 1) (draw_bytes ~kinds ~layer ~measure ~key ctx b off) in
  each 0 (off + 8)
and draw_bytes ~kinds ~layer ~measure ~key ctx b off : int =
  let tag = int_of_float (num b off) and o = off + 8 in
  (* (each command's numbers read only where it has them: most have two or none, and four reads a command were a third of the
     painter's own time) *)
  let n1 = num b o and n2 () = num b (o + 8) and n3 () = num b (o + 16) and n4 () = num b (o + 24) in
  let fl x = Js.Unsafe.inject (Js.number_of_float x) in
  match (if tag >= 0 && tag < Array.length kinds then kinds.(tag) else KOther) with
  | KFill -> let t, o = text b o in Js.Unsafe.set ctx "fillStyle" t; o
  | KStroke -> let t, o = text b o in Js.Unsafe.set ctx "strokeStyle" t; o
  | KLineWidth -> Js.Unsafe.set ctx "lineWidth" (Js.number_of_float n1); o + 8
  | KAlpha -> Js.Unsafe.set ctx "globalAlpha" (Js.number_of_float n1); o + 8
  | KFont -> let t, o = text b o in Js.Unsafe.set ctx "font" t; o
  | KCap -> let t, o = text b o in Js.Unsafe.set ctx "lineCap" t; o
  | KJoin -> let t, o = text b o in Js.Unsafe.set ctx "lineJoin" t; o
  | KBlend -> let t, o = text b o in Js.Unsafe.set ctx "globalCompositeOperation" t; o
  | KSave -> ignore (Js.Unsafe.meth_call ctx "save" [||]); o
  | KRestore -> ignore (Js.Unsafe.meth_call ctx "restore" [||]); o
  | KTranslate -> ignore (Js.Unsafe.meth_call ctx "translate" [| fl n1; fl (n2 ()) |]); o + 16
  | KRotate -> ignore (Js.Unsafe.meth_call ctx "rotate" [| fl n1 |]); o + 8
  | KScale -> ignore (Js.Unsafe.meth_call ctx "scale" [| fl n1; fl (n2 ()) |]); o + 16
  | KBegin -> ignore (Js.Unsafe.meth_call ctx "beginPath" [||]); o
  | KMoveTo -> ignore (Js.Unsafe.meth_call ctx "moveTo" [| fl n1; fl (n2 ()) |]); o + 16
  | KLineTo -> ignore (Js.Unsafe.meth_call ctx "lineTo" [| fl n1; fl (n2 ()) |]); o + 16
  | KQuadTo -> ignore (Js.Unsafe.meth_call ctx "quadraticCurveTo" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()) |]); o + 32
  | KBezierTo -> ignore (Js.Unsafe.meth_call ctx "bezierCurveTo" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()); fl (num b (o + 32)); fl (num b (o + 40)) |]); o + 48
  | KArc -> ignore (Js.Unsafe.meth_call ctx "arc" [| fl n1; fl (n2 ()); fl (Float.abs (n3 ())); fl (n4 ()); fl (num b (o + 32)) |]); o + 40
  | KEllipse -> ignore (Js.Unsafe.meth_call ctx "ellipse" [| fl n1; fl (n2 ()); fl (Float.abs (n3 ())); fl (Float.abs (n4 ())); fl (num b (o + 32)); fl (num b (o + 40)); fl (num b (o + 48)) |]); o + 56
  | KRectPath -> ignore (Js.Unsafe.meth_call ctx "rect" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()) |]); o + 32
  | KRoundRect -> ignore (Js.Unsafe.meth_call ctx "roundRect" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()); fl (num b (o + 32)) |]); o + 40
  | KClose -> ignore (Js.Unsafe.meth_call ctx "closePath" [||]); o
  | KFillPath -> ignore (Js.Unsafe.meth_call ctx "fill" [||]); o
  | KStrokePath -> ignore (Js.Unsafe.meth_call ctx "stroke" [||]); o
  | KClip -> ignore (Js.Unsafe.meth_call ctx "clip" [||]); o
  | KFillRect -> ignore (Js.Unsafe.meth_call ctx "fillRect" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()) |]); o + 32
  | KStrokeRect -> ignore (Js.Unsafe.meth_call ctx "strokeRect" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()) |]); o + 32
  | KFillText -> let t, o = text b o in ignore (Js.Unsafe.meth_call ctx "fillText" [| Js.Unsafe.inject t; fl (num b o); fl (num b (o + 8)) |]); o + 16
  | KLinear | KRadial ->
    let radial = (match kinds.(tag) with KRadial -> true | _ -> false) in
    let g = if radial then Js.Unsafe.meth_call ctx "createRadialGradient" [| fl n1; fl (n2 ()); fl (Float.abs (n3 ())); fl (n4 ()); fl (num b (o + 32)); fl (Float.abs (num b (o + 40))) |]
            else Js.Unsafe.meth_call ctx "createLinearGradient" [| fl n1; fl (n2 ()); fl (n3 ()); fl (n4 ()) |] in
    let o = o + (if radial then 48 else 32) in
    (* the stops: a list of Stop Float Text, each its constructor's place (0) then its two fields *)
    let ns = int_of_float (num b o) in
    let rec stops k o = if k >= ns then o else
      (let at = num b (o + 8) in let c, o2 = text b (o + 16) in
       ignore (Js.Unsafe.meth_call g "addColorStop" [| fl (Float.min 1. (Float.max 0. at)); Js.Unsafe.inject c |]); stops (k + 1) o2) in
    let o = stops 0 (o + 8) in
    Js.Unsafe.set ctx "fillStyle" g; o
  | KGroup -> ignore (Js.Unsafe.meth_call ctx "save" [||]); let o = run_bytes ~kinds ~layer ~measure ~key ctx b o in ignore (Js.Unsafe.meth_call ctx "restore" [||]); o
  | KSeq -> run_bytes ~kinds ~layer ~measure ~key ctx b o
  | KLayer | KBlit ->
    let w = num b o and h = num b (o + 8) and hk = int_of_float (num b (o + 16)) in
    let img = layer_image (key hk) w h
        (fun lc -> match layer hk with None -> false | Some lb -> ignore (run_bytes ~kinds ~layer ~measure ~key lc lb 0); true) in
    (match kinds.(tag) with
     | KBlit ->
       let g k = num b (o + 24 + 8 * k) in
       Option.iter (fun img -> blit ctx img (g 0) (g 1) (g 2) (g 3) (g 4) (g 5) (g 6) (g 7)) img;
       o + 24 + 64
     | _ ->
       Option.iter (fun img -> ignore (Js.Unsafe.meth_call ctx "drawImage" [| Js.Unsafe.inject img; f 0.; f 0.; f w; f h |])) img;
       o + 24)
  | KAlign -> let t, o = text b o in Js.Unsafe.set ctx "textAlign" t; o
  | KPanel ->
    let cnt = int_of_float n1 in
    let rec texts i o acc = if i >= cnt then (List.rev acc, o) else (let t, o = text b o in texts (i + 1) o (t :: acc)) in
    let ps, o = texts 0 (o + 8) [] in
    let j, o = text b o in let sp, o = text b o in
    let g i = num b (o + 8 * i) in
    let room = g 0 and mw = g 1 and k = g 2 and x = g 3 and y = g 4 and tx = g 5 and pl = g 6 and pw = g 7 and c = g 8 <> 0. in
    let rad = g 9 and lh = g 10 and ph = g 11 and tdy = g 12 and gap = g 13 in
    let pf, o = text b (o + 8 * 14) in let fl, o = text b o in
    panel ctx ps j sp room mw k x y tx pl pw c rad lh ph tdy gap pf fl; o
  | KSmooth -> Js.Unsafe.set ctx "imageSmoothingEnabled" (Js.bool (n1 <> 0.)); o + 8
  | KDash -> set_dash ctx n1 (n2 ()); o + 16
  | KMeasure ->
    let ft, o = text b o in let t, o = text b o in let hk = int_of_float (num b o) in
    (match measure hk (measure_in ctx ft t) with None -> () | Some mb -> ignore (run_bytes ~kinds ~layer ~measure ~key ctx mb 0)); o + 8
  | KStrokeText -> let t, o = text b o in ignore (Js.Unsafe.meth_call ctx "strokeText" [| Js.Unsafe.inject t; fl (num b o); fl (num b (o + 8)) |]); o + 16
  | KIdentity -> call ctx "setTransform" [| f 1.; f 0.; f 0.; f 1.; f 0.; f 0. |]; o
  | KBelow ->
    call ctx "save" [||]; call ctx "translate" [| f 0.; f !cursor |]; let o = run_bytes ~kinds ~layer ~measure ~key ctx b o in call ctx "restore" [||]; o
  | KArcBack -> ignore (Js.Unsafe.meth_call ctx "arc" [| fl n1; fl (n2 ()); fl (Float.abs (n3 ())); fl (n4 ()); fl (num b (o + 32)); Js.Unsafe.inject Js._true |]); o + 40
  | KRoundRectR -> round_rect_r ctx n1 (n2 ()) (n3 ()) (n4 ()) (num b (o + 32)) (num b (o + 40)) (num b (o + 48)) (num b (o + 56)); o + 64
  | KBaseline -> let t, o = text b o in Js.Unsafe.set ctx "textBaseline" t; o
  | KTextBox ->
    let t, o = text b o in
    text_box ctx t (num b o) (num b (o + 8)) (num b (o + 16)) (num b (o + 24)) (num b (o + 32)) (num b (o + 40)); o + 48
  | KPixels ->
    let sw = int_of_float (num b (o + 32)) and sh = int_of_float (num b (o + 40)) and n = int_of_float (num b (o + 48)) in
    let at = o + 56 in
    draw_pixels ctx n1 (n2 ()) (n3 ()) (n4 ()) sw sh (fun k -> if k < n then int_of_float (num b (at + 8 * k)) else 0);
    at + 8 * n
  | KOther -> failwith ("a draw the painter does not know, at place " ^ string_of_int tag)

(* paint a painting [w] x [h] whose draws are the list at [off] of [b] *)
let paint_bytes ~kinds ~layer ~measure ~key (canvas : Dom_html.element Js.t) w h (b : bytes_view) off =
  let ctx = prepare canvas w h in
  call ctx "save" [||];
  ignore (run_bytes ~kinds ~layer ~measure ~key ctx b off);
  call ctx "restore" [||]
