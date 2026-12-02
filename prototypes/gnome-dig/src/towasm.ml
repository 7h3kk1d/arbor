(* gnome-dig: typed terms -> the lower IR (wasm.ml) -> a WebAssembly module.

   One fragment per term, cached by the term's hash (the same hash the other
   levels are keyed by); an app is linked from its fragments, following the
   terms it refers to, into one module, and optimized once (lower/opt.mjs).

   Representation:
     Int, Bool        i32            Float        f64
     Text             (ref $text)    an array of bytes
     Floats, Ints     the persistent chunked arrays of src/parr.re
     a record         a struct, fields in label order (interned by structure)
     a list           (ref null $cell), cells holding anyref (numbers boxed)

   Functions: a term that is a function is a Wasm function named by its hash;
   a term that is a value is a getter computing it once. A local `let` or
   `let rec` of a lambda is lifted to a function of its own, the outer
   variables it uses becoming parameters (to a fixpoint, for recursion). A
   call in tail position is a return_call. Literals are folded.

   Not compiled (Unsupported: the term stays on the VM): a function used as a
   value (passed, returned, stored, partly applied), variants and declared
   types, polymorphism that is not erased, holes and marks, tests. Where the
   VM would compute an indeterminate value (an index out of range), compiled
   code traps. *)

open Wasm

exception Unsupported of string
let unsupported s = raise (Unsupported s)

(* ---- types: interned by structure, the runtime's first ------------------------------ *)

type key = KName of string | KRec of (string * vt) list

let type_list : comp list ref = ref []   (* reversed *)
let type_index : (key, int) Hashtbl.t = Hashtbl.create 64
let intern (k : key) (mk : int -> comp) : int =
  match Hashtbl.find_opt type_index k with
  | Some i -> i
  | None ->
    let i = List.length !type_list in
    Hashtbl.replace type_index k i;
    type_list := Struct [] :: !type_list;           (* a placeholder, so the comp may refer to i *)
    let c = mk i in
    type_list := List.mapi (fun j x -> if j = 0 then c else x) !type_list;
    i
let all_types () = List.rev !type_list

let t_cf = intern (KName "cf") (fun _ -> Array (V F32, true))
let t_ci = intern (KName "ci") (fun _ -> Array (V I32, true))
let t_sf = intern (KName "sf") (fun _ -> Array (V (Ref (false, t_cf)), true))
let t_si = intern (KName "si") (fun _ -> Array (V (Ref (false, t_ci)), true))
let t_floats = intern (KName "floats") (fun _ -> Struct [ (V I32, false); (V (Ref (false, t_sf)), false) ])
let t_ints = intern (KName "ints") (fun _ -> Struct [ (V I32, false); (V (Ref (false, t_si)), false) ])
let t_cell = intern (KName "cell") (fun i -> Struct [ (V Any, false); (V (Ref (true, i)), false) ])
let t_boxi = intern (KName "boxi") (fun _ -> Struct [ (V I32, false) ])
let t_boxf = intern (KName "boxf") (fun _ -> Struct [ (V F64, false) ])
let t_text = intern (KName "text") (fun _ -> Array (I8, true))
let rec_type (fs : (string * vt) list) = intern (KRec fs) (fun _ -> Struct (List.map (fun (_, v) -> (V v, false)) fs))
(* the records #floatsSetMany and #intsSetMany take *)
let t_wf = rec_type [ ("i", I32); ("x", F64) ]
let t_wi = rec_type [ ("i", I32); ("x", I32) ]

let r_text = Ref (false, t_text) and r_floats = Ref (false, t_floats) and r_ints = Ref (false, t_ints) and r_list = Ref (true, t_cell)

(* ---- arbor types ------------------------------------------------------------------------ *)

type cx = { st : Store.t; cctx : Check.ctx }

let make_cx st =
  let env : Check.env =
    { type_of = (fun r -> Pipeline.type_of st r); decl_of = (fun r -> Pipeline.decl_of st r); alias_of = (fun r -> Pipeline.alias_of st r) } in
  { st; cctx = Check.empty env }

let rec norm cx (t : Ty.t) : Ty.t =
  match Ty.strip_inferred (Check.deep cx.cctx (Ty.strip_inferred t)) with
  | Ty.Inferred a -> norm cx a
  | t -> t

let rec vt_of cx (t : Ty.t) : vt =
  match norm cx t with
  | Ty.Nat | Ty.Bool -> I32
  | Ty.Float -> F64
  | Ty.Text -> r_text
  | Ty.Floats -> r_floats
  | Ty.Ints -> r_ints
  | Ty.List _ -> r_list
  | Ty.Record fs -> Ref (false, rec_type (List.map (fun (l, a) -> (l, vt_of cx a)) fs))
  | t -> unsupported ("a value of type " ^ Ty.show t)

let box v e = match v with
  | I32 -> struct_new t_boxi [ e ] | F64 -> struct_new t_boxf [ e ] | _ -> e
let unbox v e = match v with
  | I32 -> struct_get t_boxi 0 (RefCast (false, t_boxi, e))
  | F64 -> struct_get t_boxf 0 (RefCast (false, t_boxf, e))
  | Ref (null, t) -> RefCast (null, t, e)
  | _ -> unsupported "a list of that"

(* ---- fragments ------------------------------------------------------------------------- *)

type fragment = { funcs : func list; globals : global list; deps : Hash.t list }

let fragments : (Hash.t, fragment) Hashtbl.t = Hashtbl.create 64

let fname h = "t_" ^ Hash.short ~len:16 h
let gname h = "g_" ^ Hash.short ~len:16 h

let counter = ref 0
let fresh p = incr counter; p ^ string_of_int !counter

(* a term, as the compiler sees it *)
type shape =
  | SFun of Ty.t list * Ty.t      (* a function of these parameters (curried, all saturated) *)
  | SConst of Ty.t                (* a value *)
  | SLit of ex * Ty.t             (* a literal, folded at every use *)

let rec strip (t : Linked.t) = match t with
  | Linked.TLam b | Linked.Gen (_, b) | Linked.TApp (b, _) | Linked.Seal (b, _) -> strip b
  | Linked.Asc (b, _) -> strip b
  | _ -> t

let typed cx (h : Hash.t) : Linked.t * Ty.t =
  match Store.get cx.st (Pipeline.typecheck cx.st h).output with
  | Some (Store.Typed (m, ty)) -> (m, ty)
  | _ -> unsupported ("no typed term for " ^ Hash.short h)

(* the leading lambdas of a term: parameter types (outermost first) and the body *)
let rec lambdas (t : Linked.t) : Ty.t list * Linked.t =
  match strip t with
  | Linked.Lam (Some a, b) -> let ps, body = lambdas b in (a :: ps, body)
  | Linked.Lam (None, _) -> unsupported "a parameter with no type"
  | b -> ([], b)

let rec result_after cx (n : int) (t : Ty.t) : Ty.t =
  if n = 0 then t else match norm cx t with
    | Ty.Arrow (_, b) -> result_after cx (n - 1) b
    | t -> unsupported ("not a function of enough arguments: " ^ Ty.show t)

let float_lit (t : Linked.t) = match strip t with
  | Linked.App (f, Linked.Text s) when strip f = Linked.Builtin "floatLit" -> Flt.parse s
  | _ -> None

let shape cx (h : Hash.t) : shape =
  let m, ty = typed cx h in
  match strip m with
  | Linked.Nat n -> SLit (I32c n, Ty.Nat)
  | Linked.Bool b -> SLit (I32c (if b then 1 else 0), Ty.Bool)
  | t when float_lit t <> None -> SLit (F64c (Option.get (float_lit t)), Ty.Float)
  | Linked.Lam _ -> let ps, _ = lambdas m in SFun (ps, result_after cx (List.length ps) ty)
  | _ -> SConst ty

(* ---- lowering ---------------------------------------------------------------------------- *)

type lfun = { lname : string; arity : int; rty : Ty.t; mutable caps : (string * Ty.t) list }
type binding = BLocal of string * Ty.t | BFun of lfun

type fctx = {
  cx : cx;
  scope : (string, unit) Hashtbl.t;           (* this function's parameters and locals *)
  mutable free : (string * Ty.t) list;        (* outer variables used: parameters to add *)
  results : vt list;
  out : func list ref;                        (* functions lifted out of this term *)
  deps : Hash.t list ref;
}

let use_var fc n ty =
  if not (Hashtbl.mem fc.scope n) && not (List.mem_assoc n fc.free) then fc.free <- (n, ty) :: fc.free;
  Get n

let local fc n = Hashtbl.replace fc.scope n ()

(* runtime built-ins: name -> (function, parameter types, result) *)
let builtins : (string * (string * Ty.t)) list =
  [ ("floatsGet", ("rt_fget", Ty.Float)); ("intsGet", ("rt_iget", Ty.Nat));
    ("floatsMake", ("rt_fmake", Ty.Floats)); ("intsMake", ("rt_imake", Ty.Ints));
    ("floatsLength", ("rt_flen", Ty.Nat)); ("intsLength", ("rt_ilen", Ty.Nat));
    ("floatsSet", ("rt_fset", Ty.Floats)); ("intsSet", ("rt_iset", Ty.Ints));
    ("floatsSetMany", ("rt_fsetmany", Ty.Floats)); ("intsSetMany", ("rt_isetmany", Ty.Ints));
    ("floatsOfList", ("rt_fofList", Ty.Floats)); ("intsOfList", ("rt_iofList", Ty.Ints));
    ("floatsDigest", ("rt_fdigest", Ty.Text)); ("intsDigest", ("rt_idigest", Ty.Text));
    ("showInt", ("rt_showInt", Ty.Text)); ("length", ("rt_tlen", Ty.Nat));
    ("f32", ("rt_f32", Ty.Float)); ("toFloat", ("rt_toFloat", Ty.Float));
    ("floor", ("rt_floor", Ty.Nat)); ("truncate", ("rt_truncate", Ty.Nat)); ("round", ("rt_round", Ty.Nat));
    ("sqrt", ("rt_sqrt", Ty.Float)) ]

let rec lower (fc : fctx) (env : binding list) (tail : bool) (t : Linked.t) : ex * Ty.t =
  let cx = fc.cx in
  match t with
  | Linked.TLam b | Linked.Gen (_, b) | Linked.TApp (b, _) | Linked.Seal (b, _) -> lower fc env tail b
  | Linked.Asc (b, ty) -> let e, ty' = lower fc env tail b in (e, (match norm cx ty' with Ty.List Ty.Unknown -> ty | _ -> ty'))
  | Linked.Bound i ->
    (match List.nth_opt env i with
     | Some (BLocal (n, ty)) -> (use_var fc n ty, ty)
     | Some (BFun _) -> unsupported "a local function used as a value"
     | None -> unsupported "an unbound variable")
  | Linked.Ref h ->
    (match shape cx h with
     | SLit (e, ty) -> (e, ty)
     | SConst ty -> fc.deps := h :: !(fc.deps); (Call (gname h, []), ty)
     | SFun _ -> unsupported "a term's function used as a value")
  | Linked.Nat n -> (I32c n, Ty.Nat)
  | Linked.Bool b -> (I32c (if b then 1 else 0), Ty.Bool)
  | Linked.Text s -> (ArrayNewFixed (t_text, List.init (String.length s) (fun k -> I32c (Char.code s.[k]))), Ty.Text)
  | Linked.Nil -> (RefNull t_cell, Ty.List Ty.Unknown)
  | Linked.Cons (a, b) ->
    let ea, ta = lower fc env false a in
    let eb, tb = lower fc env false b in
    (struct_new t_cell [ box (vt_of cx ta) ea; eb ], (match norm cx tb with Ty.List Ty.Unknown -> Ty.List ta | t -> t))
  | Linked.If (c, a, b) ->
    let ec, _ = lower fc env false c in
    let ea, ta = lower fc env tail a in
    let eb, tb = lower fc env tail b in
    let ty = (match norm cx ta with Ty.List Ty.Unknown -> tb | _ -> ta) in
    (If ([ vt_of cx ty ], ec, ea, eb), ty)
  | Linked.Let (e, body) ->
    (match strip e with
     | Linked.Lam _ ->
       let lf = lift fc env None e in
       lower fc (BFun lf :: env) tail body
     | _ ->
       let ee, te = lower fc env false e in
       let n = fresh "v" in
       local fc n;
       let eb, tb = lower fc (BLocal (n, te) :: env) tail body in
       (Let (n, vt_of cx te, ee, eb), tb))
  | Linked.LetRec (ty, e, body) ->
    let lf = lift fc env (Some ty) e in
    lower fc (BFun lf :: env) tail body
  | Linked.Record fs ->
    let fs = List.sort (fun (a, _) (b, _) -> compare a b) fs in
    let low = List.map (fun (l, e) -> let ee, te = lower fc env false e in (l, ee, te)) fs in
    let tyfs = List.map (fun (l, _, te) -> (l, te)) low in
    let rt = rec_type (List.map (fun (l, te) -> (l, vt_of cx te)) tyfs) in
    (struct_new rt (List.map (fun (_, ee, _) -> ee) low), Ty.Record tyfs)
  | Linked.Proj (e, l) ->
    let ee, te = lower fc env false e in
    (match norm cx te with
     | Ty.Record fs ->
       let rt = rec_type (List.map (fun (l, a) -> (l, vt_of cx a)) fs) in
       let rec idx k = function [] -> unsupported ("no field " ^ l) | (x, a) :: rest -> if x = l then (k, a) else idx (k + 1) rest in
       let k, a = idx 0 fs in
       (struct_get rt k ee, a)
     | t -> unsupported ("a field of " ^ Ty.show t))
  | Linked.Update (e, ups) ->
    let ee, te = lower fc env false e in
    (match norm cx te with
     | Ty.Record fs ->
       let rt = rec_type (List.map (fun (l, a) -> (l, vt_of cx a)) fs) in
       let n = fresh "u" in
       local fc n;
       let ups = List.map (fun (l, x) -> (l, fst (lower fc env false x))) ups in
       (Let (n, Ref (false, rt), ee,
             struct_new rt (List.mapi (fun k (l, _) -> match List.assoc_opt l ups with Some x -> x | None -> struct_get rt k (Get n)) fs)),
        te)
     | t -> unsupported ("an update of " ^ Ty.show t))
  | Linked.ListCase (s, nil, cons) ->
    let es, ts = lower fc env false s in
    let el = (match norm cx ts with Ty.List a -> a | t -> unsupported ("a list case on " ^ Ty.show t)) in
    let sn = fresh "s" and hn = fresh "h" and tn = fresh "t" in
    local fc sn; local fc hn; local fc tn;
    let en, tnil = lower fc env tail nil in
    let ec, tcons = lower fc (BLocal (tn, Ty.List el) :: BLocal (hn, el) :: env) tail cons in
    let ty = (match norm cx tnil with Ty.List Ty.Unknown -> tcons | _ -> tnil) in
    let cell = ref_as_non_null (Get sn) in
    (Let (sn, r_list, es,
          If ([ vt_of cx ty ], ref_is_null (Get sn), en,
              Let (hn, vt_of cx el, unbox (vt_of cx el) (struct_get t_cell 0 cell),
                   Let (tn, r_list, struct_get t_cell 1 cell, ec)))),
     ty)
  | Linked.App _ -> lower_app fc env tail t
  | Linked.Lam _ -> unsupported "a lambda used as a value"
  | Linked.Inj _ | Linked.Case _ -> unsupported "variants"
  | Linked.Hole _ | Linked.Mark _ -> unsupported "a hole or a mark"
  | Linked.Expect _ -> unsupported "a test"
  | Linked.Struct _ | Linked.Open _ -> unsupported "modules"
  | Linked.Decl _ | Linked.Alias _ -> unsupported "a type declaration"
  | Linked.Prim _ | Linked.Builtin _ -> unsupported "a primitive used as a value"
  | Linked.Free x -> unsupported ("an open name " ^ x)

and lower_app fc env tail t =
  let cx = fc.cx in
  let rec spine t args = match t with
    | Linked.App (f, a) -> spine f (a :: args)
    | Linked.TApp (f, _) | Linked.Gen (_, f) | Linked.TLam f | Linked.Asc (f, _) -> spine f args
    | f -> (f, args) in
  let head, args = spine t [] in
  let call name results args ty =
    if tail && results = fc.results then (RCall (name, args), ty) else (Call (name, args), ty) in
  match head, args with
  | Linked.Builtin "floatLit", [ Linked.Text s ] ->
    (match Flt.parse s with Some x -> (F64c x, Ty.Float) | None -> unsupported "a float literal")
  | Linked.Prim o, [ a; b ] ->
    let ea, ta = lower fc env false a in
    let eb, _ = lower fc env false b in
    (match o with
     | Prim.Add -> (i32_add ea eb, Ty.Nat) | Prim.Sub -> (i32_sub ea eb, Ty.Nat) | Prim.Mul -> (i32_mul ea eb, Ty.Nat)
     | Prim.Div -> (Call ("rt_fdiv", [ ea; eb ]), Ty.Nat) | Prim.Mod -> (Call ("rt_fmod", [ ea; eb ]), Ty.Nat)
     | Prim.Lt -> (i32_lt ea eb, Ty.Bool)
     | Prim.FAdd -> (f64_add ea eb, Ty.Float) | Prim.FSub -> (f64_sub ea eb, Ty.Float)
     | Prim.FMul -> (f64_mul ea eb, Ty.Float) | Prim.FDiv -> (f64_div ea eb, Ty.Float)
     | Prim.FLt -> (f64_lt ea eb, Ty.Bool)
     | Prim.Concat -> (Call ("rt_concat", [ ea; eb ]), Ty.Text)
     | Prim.Eq ->
       (match norm cx ta with
        | Ty.Nat | Ty.Bool -> (i32_eq ea eb, Ty.Bool)
        | Ty.Float -> (Call ("rt_feq", [ ea; eb ]), Ty.Bool)
        | Ty.Text -> (Call ("rt_teq", [ ea; eb ]), Ty.Bool)
        | t -> unsupported ("== on " ^ Ty.show t))
     | Prim.Cons -> unsupported "(::) as a primitive")
  | Linked.Builtin b, args ->
    (match List.assoc_opt b builtins with
     | Some (f, ty) -> (Call (f, List.map (fun a -> fst (lower fc env false a)) args), ty)
     | None -> unsupported ("the built-in #" ^ b))
  | Linked.Bound i, args ->
    (match List.nth_opt env i with
     | Some (BFun lf) when lf.arity = List.length args ->
       let caps = List.map (fun (n, ty) -> use_var fc n ty) lf.caps in
       call lf.lname [ vt_of cx lf.rty ] (caps @ List.map (fun a -> fst (lower fc env false a)) args) lf.rty
     | Some (BFun _) -> unsupported "a local function not applied to all its arguments"
     | _ -> unsupported "a call of a function value")
  | Linked.Ref h, args ->
    (match shape cx h with
     | SFun (ps, r) when List.length ps = List.length args ->
       fc.deps := h :: !(fc.deps);
       call (fname h) [ vt_of cx r ] (List.map (fun a -> fst (lower fc env false a)) args) r
     | SFun _ -> unsupported "a term's function not applied to all its arguments"
     | _ -> unsupported "a call of a value")
  | Linked.Lam (_, _), [ a ] -> lower fc env tail (Linked.Let (a, (match strip head with Linked.Lam (_, b) -> b | _ -> assert false)))
  | _ -> unsupported "a call of something else"

(* lift a lambda bound by let (rec_ty None) or let rec (Some its type) *)
and lift (fc : fctx) (env : binding list) (rec_ty : Ty.t option) (e : Linked.t) : lfun =
  let cx = fc.cx in
  let ptys, body = lambdas e in
  let arity = List.length ptys in
  let lf = { lname = fresh "f"; arity; rty = (match rec_ty with Some ty -> result_after cx arity ty | None -> Ty.Unknown); caps = [] } in
  let self_env = match rec_ty with Some _ -> [ BFun lf ] | None -> [] in
  let mark = List.length !(fc.out) in
  let rec attempt k (lf : lfun) =
    (* drop what an earlier attempt lifted *)
    fc.out := List.filteri (fun i _ -> i >= List.length !(fc.out) - mark) !(fc.out);
    let pnames = List.map (fun _ -> fresh "p") ptys in
    let scope = Hashtbl.create 16 in
    List.iter (fun n -> Hashtbl.replace scope n ()) pnames;
    let rty = lf.rty in
    let inner = { cx; scope; free = []; results = (match rty with Ty.Unknown -> [] | t -> [ vt_of cx t ]); out = fc.out; deps = fc.deps } in
    let penv = List.rev (List.map2 (fun n ty -> BLocal (n, ty)) pnames ptys) in
    let eb, tb = lower inner (penv @ self_env @ env) (rty <> Ty.Unknown) body in
    let rty = (match rty with Ty.Unknown -> tb | t -> t) in
    let caps = List.sort compare inner.free in
    if caps = List.sort compare lf.caps || k > 12 then begin
      fc.out := { name = lf.lname; params = List.map (fun (n, ty) -> (n, vt_of cx ty)) caps @ List.map2 (fun n ty -> (n, vt_of cx ty)) pnames ptys;
                  results = [ vt_of cx rty ]; body = eb; export = false } :: !(fc.out);
      { lf with rty; caps }
    end else begin
      lf.caps <- caps;
      attempt (k + 1) { lf with rty }
    end
  in
  let done_ = attempt 0 lf in
  (* the binding the body sees is the final one (its captures and result) *)
  lf.caps <- done_.caps;
  { done_ with lname = lf.lname }

(* ---- a term's fragment --------------------------------------------------------------------- *)

let fragment cx (h : Hash.t) : fragment =
  match Hashtbl.find_opt fragments h with
  | Some f -> f
  | None ->
    let m, ty = typed cx h in
    let out = ref [] and deps = ref [] in
    let f =
      match shape cx h with
      | SLit _ -> { funcs = []; globals = []; deps = [] }
      | SFun (ptys, r) ->
        let ptys', body = lambdas m in
        ignore ptys;
        let pnames = List.map (fun _ -> fresh "p") ptys' in
        let scope = Hashtbl.create 16 in
        List.iter (fun n -> Hashtbl.replace scope n ()) pnames;
        let fc = { cx; scope; free = []; results = [ vt_of cx r ]; out; deps } in
        let penv = List.rev (List.map2 (fun n ty -> BLocal (n, ty)) pnames ptys') in
        let eb, _ = lower fc penv true body in
        if fc.free <> [] then unsupported "a term with free variables";
        { funcs = { name = fname h; params = List.map2 (fun n ty -> (n, vt_of cx ty)) pnames ptys'; results = [ vt_of cx r ]; body = eb; export = false }
                  :: !out;
          globals = []; deps = !deps }
      | SConst _ ->
        (* computed once, on first use *)
        let fc = { cx; scope = Hashtbl.create 16; free = []; results = [ vt_of cx ty ]; out; deps } in
        let eb, tb = lower fc [] false m in
        let v = vt_of cx tb in
        let cache = "c_" ^ Hash.short ~len:16 h and flag = "k_" ^ Hash.short ~len:16 h in
        let cache_ty, init, store, load =
          (match v with
           | Ref (_, t) -> (Ref (true, t), RefNull t, (fun e -> GSet (cache, e)), ref_as_non_null (GGet cache))
           | I32 -> (I32, I32c 0, (fun e -> GSet (cache, e)), GGet cache)
           | F64 -> (F64, F64c 0., (fun e -> GSet (cache, e)), GGet cache)
           | _ -> unsupported "a constant of that type") in
        { funcs = { name = gname h; params = []; results = [ v ];
                    body = Seq [ When (i32_eqz (GGet flag), Seq [ store eb; GSet (flag, I32c 1) ]); load ]; export = false } :: !out;
          globals = [ { gname = cache; gty = cache_ty; ginit = init }; { gname = flag; gty = I32; ginit = I32c 0 } ];
          deps = !deps }
    in
    Hashtbl.replace fragments h f;
    f

(* ---- the runtime ---------------------------------------------------------------------------- *)

let rt : func list =
  let g n = Get n and i n = I32c n in
  let fn ?(export = false) name params results body = { name; params; results; body; export } in
  let chunk_f a ix = array_get t_cf (array_get t_sf (struct_get t_floats 1 a) (i32_shr ix (i 10))) (i32_and ix (i 1023)) in
  let chunk_i a ix = array_get t_ci (array_get t_si (struct_get t_ints 1 a) (i32_shr ix (i 10))) (i32_and ix (i 1023)) in
  (* arrays: make (n copies of x), fill chunks, set many from a list of records *)
  let mk name t_c t_s t_arr ev x_vt =
    [ fn ("rt_fill_" ^ name) [ ("s", Ref (false, t_s)); ("j", I32); ("k", I32); ("n", I32); ("x", x_vt) ] []
        (If ([], i32_ge (g "j") (g "k"), Nop,
             Let ("len", I32, If ([ I32 ], i32_lt (i32_sub (g "n") (i32_mul (g "j") (i 1024))) (i 1024), i32_sub (g "n") (i32_mul (g "j") (i 1024)), i 1024),
             Seq [ array_set t_s (g "s") (g "j") (array_new t_c (ev (g "x")) (g "len"));
                   RCall ("rt_fill_" ^ name, [ g "s"; i32_add (g "j") (i 1); g "k"; g "n"; g "x" ]) ])));
      fn ("rt_" ^ name ^ "make") [ ("n", I32); ("x", x_vt) ] [ Ref (false, t_arr) ]
        (Let ("k", I32, i32_div (i32_add (g "n") (i 1023)) (i 1024),
         Let ("s", Ref (false, t_s), array_new t_s (array_new_default t_c (i 0)) (g "k"),
              Seq [ Call ("rt_fill_" ^ name, [ g "s"; i 0; g "k"; g "n"; g "x" ]); struct_new t_arr [ g "n"; g "s" ] ]))) ] in
  let setmany name t_c t_s t_arr t_w ev =
    [ fn ("rt_smgo_" ^ name) [ ("ns", Ref (false, t_s)); ("fresh", Ref (false, t_ci)); ("ws", r_list) ] []
        (If ([], ref_is_null (g "ws"), Nop,
         Let ("w", Ref (false, t_w), RefCast (false, t_w, struct_get t_cell 0 (ref_as_non_null (g "ws"))),
         Let ("ix", I32, struct_get t_w 0 (g "w"),
         Let ("j", I32, i32_shr (g "ix") (i 10),
         Seq [ When (i32_eqz (array_get t_ci (g "fresh") (g "j")),
                     Let ("old", Ref (false, t_c), array_get t_s (g "ns") (g "j"),
                     Let ("len", I32, array_len (g "old"),
                     Let ("nc", Ref (false, t_c), array_new_default t_c (g "len"),
                          Seq [ array_copy t_c t_c (g "nc") (i 0) (g "old") (i 0) (g "len");
                                array_set t_s (g "ns") (g "j") (g "nc"); array_set t_ci (g "fresh") (g "j") (i 1) ]))));
               array_set t_c (array_get t_s (g "ns") (g "j")) (i32_and (g "ix") (i 1023)) (ev (struct_get t_w 1 (g "w")));
               RCall ("rt_smgo_" ^ name, [ g "ns"; g "fresh"; struct_get t_cell 1 (ref_as_non_null (g "ws")) ]) ])))));
      fn ("rt_" ^ name ^ "setmany") [ ("a", Ref (false, t_arr)); ("ws", r_list) ] [ Ref (false, t_arr) ]
        (If ([ Ref (false, t_arr) ], ref_is_null (g "ws"), g "a",
         Let ("s", Ref (false, t_s), struct_get t_arr 1 (g "a"),
         Let ("n", I32, array_len (g "s"),
         Let ("ns", Ref (false, t_s), array_new t_s (array_get t_s (g "s") (i 0)) (g "n"),
         Let ("fresh", Ref (false, t_ci), array_new_default t_ci (g "n"),
              Seq [ array_copy t_s t_s (g "ns") (i 0) (g "s") (i 0) (g "n");
                    Call ("rt_smgo_" ^ name, [ g "ns"; g "fresh"; g "ws" ]);
                    struct_new t_arr [ struct_get t_arr 0 (g "a"); g "ns" ] ])))))) ] in
  (* ofList: count, make, then write each element *)
  let oflist name t_c t_s t_arr unb ev x0 =
    [ fn ("rt_count_" ^ name) [ ("l", r_list); ("n", I32) ] [ I32 ]
        (If ([ I32 ], ref_is_null (g "l"), g "n", RCall ("rt_count_" ^ name, [ struct_get t_cell 1 (ref_as_non_null (g "l")); i32_add (g "n") (i 1) ])));
      fn ("rt_put_" ^ name) [ ("a", Ref (false, t_arr)); ("l", r_list); ("k", I32) ] []
        (If ([], ref_is_null (g "l"), Nop,
         Seq [ array_set t_c (array_get t_s (struct_get t_arr 1 (g "a")) (i32_shr (g "k") (i 10))) (i32_and (g "k") (i 1023))
                 (ev (unb (struct_get t_cell 0 (ref_as_non_null (g "l")))));
               RCall ("rt_put_" ^ name, [ g "a"; struct_get t_cell 1 (ref_as_non_null (g "l")); i32_add (g "k") (i 1) ]) ]));
      fn ("rt_" ^ name ^ "ofList") [ ("l", r_list) ] [ Ref (false, t_arr) ]
        (Let ("a", Ref (false, t_arr), Call ("rt_" ^ name ^ "make", [ Call ("rt_count_" ^ name, [ g "l"; i 0 ]); x0 ]),
              Seq [ Call ("rt_put_" ^ name, [ g "a"; g "l"; i 0 ]); g "a" ])) ] in
  (* text *)
  let hex = fn "rt_hex" [ ("d", I32) ] [ I32 ] (If ([ I32 ], i32_lt (g "d") (i 10), i32_add (g "d") (i 48), i32_add (g "d") (i 87))) in
  let fnv name t_c t_s t_arr bits =
    [ fn ("rt_fnv_" ^ name) [ ("a", Ref (false, t_arr)); ("k", I32); ("n", I32); ("h", I32) ] [ I32 ]
        (If ([ I32 ], i32_ge (g "k") (g "n"), g "h",
         Let ("w", I32, bits (array_get t_c (array_get t_s (struct_get t_arr 1 (g "a")) (i32_shr (g "k") (i 10))) (i32_and (g "k") (i 1023))),
         let byte h s = i32_mul (i32_xor h (i32_and (i32_shr_u (g "w") (i s)) (i 255))) (i 0x01000193) in
         RCall ("rt_fnv_" ^ name, [ g "a"; i32_add (g "k") (i 1); g "n"; byte (byte (byte (byte (g "h") 0) 8) 16) 24 ]))));
      fn ("rt_" ^ name ^ "digest") [ ("a", Ref (false, t_arr)) ] [ r_text ]
        (Let ("h", I32, Call ("rt_fnv_" ^ name, [ g "a"; i 0; struct_get t_arr 0 (g "a"); i (-2128831035) (* 0x811c9dc5 *) ]),
         Let ("t", r_text, array_new_default t_text (i 8),
              Seq (List.init 8 (fun k -> array_set t_text (g "t") (i k) (Call ("rt_hex", [ i32_and (i32_shr_u (g "h") (i (28 - 4 * k))) (i 15) ])))
                   @ [ g "t" ])))) ] in
  let concat = fn "rt_concat" [ ("a", r_text); ("b", r_text) ] [ r_text ]
      (Let ("la", I32, array_len (g "a"), Let ("lb", I32, array_len (g "b"),
       Let ("t", r_text, array_new_default t_text (i32_add (g "la") (g "lb")),
            Seq [ array_copy t_text t_text (g "t") (i 0) (g "a") (i 0) (g "la");
                  array_copy t_text t_text (g "t") (g "la") (g "b") (i 0) (g "lb"); g "t" ])))) in
  let teq = [ fn "rt_teqgo" [ ("a", r_text); ("b", r_text); ("k", I32) ] [ I32 ]
                (If ([ I32 ], i32_ge (g "k") (array_len (g "a")), i 1,
                     If ([ I32 ], i32_ne (array_get_u t_text (g "a") (g "k")) (array_get_u t_text (g "b") (g "k")), i 0,
                         RCall ("rt_teqgo", [ g "a"; g "b"; i32_add (g "k") (i 1) ]))));
              fn "rt_teq" [ ("a", r_text); ("b", r_text) ] [ I32 ]
                (If ([ I32 ], i32_ne (array_len (g "a")) (array_len (g "b")), i 0, Call ("rt_teqgo", [ g "a"; g "b"; i 0 ]))) ] in
  (* decimal: digits of a non-negative n (as a negative, so the least Int works), then the sign *)
  let show_int =
    [ fn "rt_digits" [ ("m", I32); ("acc", r_text) ] [ r_text ]   (* m <= 0 *)
        (Let ("d", r_text, ArrayNewFixed (t_text, [ i32_sub (i 48) (i32_rem (g "m") (i 10)) ]),
         Let ("acc2", r_text, Call ("rt_concat", [ g "d"; g "acc" ]),
              If ([ r_text ], i32_eqz (i32_div (g "m") (i 10)), g "acc2", RCall ("rt_digits", [ i32_div (g "m") (i 10); g "acc2" ])))));
      fn "rt_showInt" [ ("n", I32) ] [ r_text ]
        (If ([ r_text ], i32_lt (g "n") (i 0),
             Call ("rt_concat", [ ArrayNewFixed (t_text, [ i 45 ]); Call ("rt_digits", [ g "n"; array_new_default t_text (i 0) ]) ]),
             Call ("rt_digits", [ i32_sub (i 0) (g "n"); array_new_default t_text (i 0) ]))) ] in
  [ fn "rt_fdiv" [ ("a", I32); ("b", I32) ] [ I32 ]
      (Let ("q", I32, i32_div (g "a") (g "b"),
            If ([ I32 ], and_ (i32_ne (i32_rem (g "a") (g "b")) (i 0)) (i32_ne (i32_lt (g "a") (i 0)) (i32_lt (g "b") (i 0))), i32_sub (g "q") (i 1), g "q")));
    fn "rt_fmod" [ ("a", I32); ("b", I32) ] [ I32 ] (i32_sub (g "a") (i32_mul (g "b") (Call ("rt_fdiv", [ g "a"; g "b" ]))));
    (* arbor's == on floats: the same bits (one NaN) *)
    fn "rt_feq" [ ("a", F64); ("b", F64) ] [ I32 ]
      (If ([ I32 ], and_ (f64_ne (g "a") (g "a")) (f64_ne (g "b") (g "b")), i 1, i64_eq (i64_of_f64_bits (g "a")) (i64_of_f64_bits (g "b"))));
    fn "rt_fget" [ ("a", r_floats); ("i", I32) ] [ F64 ] (f64_promote (chunk_f (g "a") (g "i")));
    fn "rt_iget" [ ("a", r_ints); ("i", I32) ] [ I32 ] (chunk_i (g "a") (g "i"));
    fn "rt_flen" [ ("a", r_floats) ] [ I32 ] (struct_get t_floats 0 (g "a"));
    fn "rt_ilen" [ ("a", r_ints) ] [ I32 ] (struct_get t_ints 0 (g "a"));
    fn "rt_f32" [ ("x", F64) ] [ F64 ] (f32_round (g "x"));
    fn "rt_toFloat" [ ("n", I32) ] [ F64 ] (f64_of_i32 (g "n"));
    fn "rt_floor" [ ("x", F64) ] [ I32 ] (i32_of_f64 (f64_floor (g "x")));
    fn "rt_truncate" [ ("x", F64) ] [ I32 ] (i32_of_f64 (f64_trunc (g "x")));
    fn "rt_round" [ ("x", F64) ] [ I32 ] (i32_of_f64 (f64_nearest (g "x")));
    fn "rt_sqrt" [ ("x", F64) ] [ F64 ] (f64_sqrt (g "x"));
    fn "rt_tlen" [ ("t", r_text) ] [ I32 ] (array_len (g "t"));
    fn "rt_fset" [ ("a", r_floats); ("i", I32); ("x", F64) ] [ r_floats ]
      (Call ("rt_fsetmany", [ g "a"; struct_new t_cell [ struct_new t_wf [ g "i"; g "x" ]; RefNull t_cell ] ]));
    fn "rt_iset" [ ("a", r_ints); ("i", I32); ("x", I32) ] [ r_ints ]
      (Call ("rt_isetmany", [ g "a"; struct_new t_cell [ struct_new t_wi [ g "i"; g "x" ]; RefNull t_cell ] ]));
    hex; concat ]
  @ mk "f" t_cf t_sf t_floats f32_demote F64 @ mk "i" t_ci t_si t_ints (fun x -> x) I32
  @ setmany "f" t_cf t_sf t_floats t_wf f32_demote @ setmany "i" t_ci t_si t_ints t_wi (fun x -> x)
  @ oflist "f" t_cf t_sf t_floats (unbox F64) f32_demote (F64c 0.) @ oflist "i" t_ci t_si t_ints (unbox I32) (fun x -> x) (I32c 0)
  @ fnv "f" t_cf t_sf t_floats i32_of_f32_bits @ fnv "i" t_ci t_si t_ints (fun x -> x)
  @ teq @ show_int
  (* what a host needs to read a result: lists and text *)
  @ [ fn ~export:true "list_is_null" [ ("l", r_list) ] [ I32 ] (ref_is_null (g "l"));
      fn ~export:true "list_head" [ ("l", r_list) ] [ Any ] (struct_get t_cell 0 (ref_as_non_null (g "l")));
      fn ~export:true "list_tail" [ ("l", r_list) ] [ r_list ] (struct_get t_cell 1 (ref_as_non_null (g "l")));
      fn ~export:true "text_length" [ ("t", Any) ] [ I32 ] (array_len (RefCast (false, t_text, g "t")));
      fn ~export:true "text_byte" [ ("t", Any); ("k", I32) ] [ I32 ] (array_get_u t_text (RefCast (false, t_text, g "t")) (g "k")) ]

(* ---- linking ---------------------------------------------------------------------------------- *)

(* the module for a term: its fragment and every fragment it reaches, the
   runtime, and the term exported as `main` *)
let link (st : Store.t) (h : Hash.t) : string =
  let cx = make_cx st in
  let seen = Hashtbl.create 64 in
  let funcs = ref [] and globals = ref [] in
  let rec visit h =
    if not (Hashtbl.mem seen h) then begin
      Hashtbl.replace seen h ();
      let f = fragment cx h in
      funcs := f.funcs @ !funcs;
      globals := f.globals @ !globals;
      List.iter visit f.deps
    end in
  visit h;
  let main =
    match shape cx h with
    | SFun _ -> fname h
    | SConst _ -> gname h
    | SLit _ -> unsupported "a literal needs no module" in
  let funcs = !funcs in
  (* the entry, exported as main *)
  let entry = List.find (fun (f : func) -> f.name = main) funcs in
  let funcs = funcs @ [ { entry with name = "main"; export = true; body = Call (main, List.map (fun (n, _) -> Get n) entry.params) } ] in
  emit_module ~globals:!globals (all_types ()) (rt @ funcs)
