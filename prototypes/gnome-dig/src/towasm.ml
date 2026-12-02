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

(* readable names for profiles: a term's path, where the host knows it *)
let paths : (Hash.t, string) Hashtbl.t = Hashtbl.create 64
let current_term = ref ""

let fname h = (match Hashtbl.find_opt paths h with Some p -> p ^ "#" | None -> "t_") ^ Hash.short ~len:16 h
let gname h = (match Hashtbl.find_opt paths h with Some p -> p ^ "#g" | None -> "g_") ^ Hash.short ~len:16 h

let counter = ref 0
let fresh p = incr counter; p ^ string_of_int !counter


(* a term, as the compiler sees it *)
type shape =
  | SFun of Ty.t list * Ty.t      (* a function of these parameters (curried, all saturated) *)
  | SConst of Ty.t                (* a value *)
  | SLit of ex * Ty.t             (* a literal, folded at every use *)
  | SModule of (string * shape) list   (* a record of functions and values, each compiled as its own *)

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

(* A term's leading lets (innermost first) and what they end in. Their values
   become the module's: a value computed once (a global), a function compiled
   once; the end is the term (a function, a value, or a record of them). *)
type pre = PLet of Linked.t | PRec of Ty.t * Linked.t
let rec prelude t acc = match strip t with
  | Linked.Let (e, rest) -> prelude rest (PLet e :: acc)
  | Linked.LetRec (ty, e, rest) -> prelude rest (PRec (ty, e) :: acc)
  | t -> (t, acc)
let is_lam e = match strip e with Linked.Lam _ -> true | _ -> false
let lam_arity e = List.length (fst (lambdas e))
let rec arrows cx n t =
  if n = 0 then ([], t) else match norm cx t with
    | Ty.Arrow (a, b) -> let ps, r = arrows cx (n - 1) b in (a :: ps, r)
    | t -> unsupported ("not a function of enough arguments: " ^ Ty.show t)

let rec shape cx (h : Hash.t) : shape =
  let m, ty = typed cx h in
  let t, pre = prelude m [] in
  match pre, strip t with
  | [], Linked.Nat n -> SLit (I32c n, Ty.Nat)
  | [], Linked.Bool b -> SLit (I32c (if b then 1 else 0), Ty.Bool)
  | [], t when float_lit t <> None -> SLit (F64c (Option.get (float_lit t)), Ty.Float)
  | _ ->
    (match fun_shape cx pre t ty with
     | Some s -> s
     | None ->
       (match strip t, norm cx ty with
        | Linked.Record fs, Ty.Record ftys ->
          let fields = List.map (fun (l, e) ->
              let fty = (try List.assoc l ftys with Not_found -> unsupported ("no field " ^ l)) in
              (l, match fun_shape cx pre e fty with Some s -> s | None -> SConst fty)) fs in
          (* a module only if it holds a function; a record of values is a value *)
          if List.exists (fun (_, s) -> match s with SFun _ -> true | _ -> false) fields then SModule fields else SConst ty
        | _ -> SConst ty))

(* is t (at the end of these lets) a function: a lambda, a let-bound one, or another term's *)
and fun_shape cx pre t ty : shape option =
  match strip t with
  | Linked.Lam _ -> let ps, r = arrows cx (lam_arity t) ty in Some (SFun (ps, r))
  | Linked.Bound k ->
    (match List.nth_opt pre k with
     | Some (PLet e) | Some (PRec (_, e)) when is_lam e -> let ps, r = arrows cx (lam_arity e) ty in Some (SFun (ps, r))
     | _ -> None)
  | Linked.Ref h' -> (match shape cx h' with SFun _ as s -> Some s | _ -> None)
  | _ -> None

(* ---- lowering ---------------------------------------------------------------------------- *)

(* Scalar replacement: a record need not be a struct. An expression of record
   type lowers to Many (its fields, in label order, as several values) when it
   is made in place (a literal, an update, a branch of them, a call of a
   function in this module, a variable bound to its fields), and to One (a
   struct) otherwise. A let binds a Many to one local a field; functions in the
   module take and return records as their fields; a struct is made only where
   the record is used whole (put in a list, stored in another record, compared,
   returned from the module). *)

type lfun = { lname : string; arity : int; ptys : Ty.t list; mutable rty : Ty.t; mutable caps : (string * Ty.t) list }
type binding =
  | BGlobal of string * Ty.t                          (* a value of the module: its getter *)
  | BInline of Ty.t list * Linked.t * binding list   (* a local non-recursive function, inlined where called *)
  | BLocal of string * Ty.t
  | BRec of (string * string * Ty.t) list * Ty.t      (* label, local, field type *)
  | BFun of lfun

type lowered = One of ex * Ty.t | Many of ex * Ty.t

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

let rec_fields cx ty = match norm cx ty with Ty.Record fs -> Some fs | _ -> None
let rec_struct cx fs = rec_type (List.map (fun (l, a) -> (l, vt_of cx a)) fs)
(* how a value of a type travels between functions in the module *)
let results_of cx ty = match rec_fields cx ty with Some fs -> List.map (fun (_, a) -> vt_of cx a) fs | None -> [ vt_of cx ty ]
let params_of cx name ty =
  match rec_fields cx ty with Some fs -> List.map (fun (l, a) -> (name ^ "_" ^ l, vt_of cx a)) fs | None -> [ (name, vt_of cx ty) ]
let bind_param cx name ty =
  match rec_fields cx ty with Some fs -> BRec (List.map (fun (l, a) -> (l, name ^ "_" ^ l, a)) fs, ty) | None -> BLocal (name, ty)
let param_names cx name ty = List.map fst (params_of cx name ty)

let ty_of = function One (_, t) | Many (_, t) -> t
let map_low f = function One (e, t) -> One (f e, t) | Many (e, t) -> Many (f e, t)

(* a record's fields into fresh locals: (locals, the binding) *)
let field_locals fc cx ty =
  match rec_fields cx ty with
  | Some fs -> let ns = List.map (fun (l, a) -> (l, fresh ("r" ^ l ^ "_"), a)) fs in List.iter (fun (_, n, _) -> local fc n) ns; ns
  | None -> unsupported "fields of a non-record"

let to_one fc (l : lowered) : ex * Ty.t =
  match l with
  | One (e, t) -> (e, t)
  | Many (e, t) ->
    let cx = fc.cx in
    let ns = field_locals fc cx t in
    let fs = Option.get (rec_fields cx t) in
    (LetM (List.map (fun (_, n, a) -> (n, vt_of cx a)) ns, e, struct_new (rec_struct cx fs) (List.map (fun (_, n, _) -> Get n) ns)), t)

let to_many fc (l : lowered) : ex * Ty.t =
  match l with
  | Many (e, t) -> (e, t)
  | One (e, t) ->
    let cx = fc.cx in
    (match rec_fields cx t with
     | Some fs ->
       let rt = rec_struct cx fs in
       let n = fresh "rs" in
       local fc n;
       (Let (n, Ref (false, rt), e, Multi (List.mapi (fun k _ -> struct_get rt k (Get n)) fs)), t)
     | None -> (e, t))

(* runtime built-ins: name -> (function, result) *)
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
    ("sqrt", ("rt_sqrt", Ty.Float)); ("code", ("rt_code", Ty.Nat)); ("fromCode", ("rt_fromCode", Ty.Text));
    ("slice", ("rt_slice", Ty.Text)) ]

(* k when e is the constant 2^k (k >= 0); -1 otherwise *)
let pow2 (e : ex) = match e with
  | I32c n when n > 0 && n land (n - 1) = 0 -> let rec lg k = if 1 lsl k = n then k else lg (k + 1) in lg 0
  | _ -> -1

let pick_ty cx ta tb = match norm cx ta with Ty.List Ty.Unknown -> tb | _ -> ta

let rec lower fc env tail t : ex * Ty.t = to_one fc (lower_any fc env tail t)

and lower_any (fc : fctx) (env : binding list) (tail : bool) (t : Linked.t) : lowered =
  let cx = fc.cx in
  match t with
  | Linked.TLam b | Linked.Gen (_, b) | Linked.TApp (b, _) | Linked.Seal (b, _) -> lower_any fc env tail b
  | Linked.Asc (b, ty) ->
    (match lower_any fc env tail b with
     | One (e, ty') -> One (e, (match norm cx ty' with Ty.List Ty.Unknown -> ty | _ -> ty'))
     | m -> m)
  | Linked.Bound i ->
    (match List.nth_opt env i with
     | Some (BLocal (n, ty)) -> One (use_var fc n ty, ty)
     | Some (BRec (fs, ty)) -> Many (Multi (List.map (fun (_, n, a) -> use_var fc n a) fs), ty)
     | Some (BGlobal (g, ty)) -> One (Call (g, []), ty)
     | Some (BFun _) | Some (BInline _) -> unsupported "a local function used as a value"
     | None -> unsupported "an unbound variable")
  | Linked.Record fs ->
    let fs = List.sort (fun (a, _) (b, _) -> compare a b) fs in
    let low = List.map (fun (l, e) -> let ee, te = lower fc env false e in (l, ee, te)) fs in
    Many (Multi (List.map (fun (_, ee, _) -> ee) low), Ty.Record (List.map (fun (l, _, te) -> (l, te)) low))
  | Linked.If (c, a, b) ->
    let ec, _ = lower fc env false c in
    let la = lower_any fc env tail a and lb = lower_any fc env tail b in
    let ty = pick_ty cx (ty_of la) (ty_of lb) in
    (match rec_fields cx ty with
     | Some _ -> Many (If (results_of cx ty, ec, fst (to_many fc la), fst (to_many fc lb)), ty)
     | None -> One (If ([ vt_of cx ty ], ec, fst (to_one fc la), fst (to_one fc lb)), ty))
  | Linked.Let (e, body) ->
    (match strip e with
     | Linked.Lam _ ->
       let ptys, lbody = lambdas e in
       lower_any fc (BInline (ptys, lbody, env) :: env) tail body
     | _ ->
       (match lower_any fc env false e with
        | Many (ee, te) ->
          let ns = field_locals fc cx te in
          let lb = lower_any fc (BRec (ns, te) :: env) tail body in
          map_low (fun eb -> LetM (List.map (fun (_, n, a) -> (n, vt_of cx a)) ns, ee, eb)) lb
        | One (ee, te) ->
          let n = fresh "v" in
          local fc n;
          let lb = lower_any fc (BLocal (n, te) :: env) tail body in
          map_low (fun eb -> Let (n, vt_of cx te, ee, eb)) lb))
  | Linked.LetRec (ty, e, body) ->
    let lf = lift fc env (Some ty) e in
    lower_any fc (BFun lf :: env) tail body
  | Linked.Proj (e, l) ->
    let field fs = let rec idx k = function [] -> unsupported ("no field " ^ l) | (x, a) :: rest -> if x = l then (k, a) else idx (k + 1) rest in idx 0 fs in
    (match strip e with
     | Linked.Ref h when (match shape cx h with SModule _ -> true | _ -> false) ->
       (match shape cx h with
        | SModule fs ->
          (match List.assoc_opt l fs with
           | Some (SConst fty) -> fc.deps := h :: !(fc.deps); One (Call (gname h ^ "." ^ l, []), fty)
           | Some (SLit (e, ty)) -> One (e, ty)
           | _ -> unsupported ("the module's function " ^ l ^ " used as a value"))
        | _ -> assert false)
     | Linked.Bound i when (match List.nth_opt env i with Some (BRec _) -> true | _ -> false) ->
       (match List.nth_opt env i with
        | Some (BRec (fs, _)) -> let _, n, a = List.find (fun (x, _, _) -> x = l) fs in One (use_var fc n a, a)
        | _ -> assert false)
     | _ ->
       (match lower_any fc env false e with
        | Many (ee, te) ->
          let ns = field_locals fc cx te in
          let _, n, a = List.find (fun (x, _, _) -> x = l) ns in
          One (LetM (List.map (fun (_, n, a) -> (n, vt_of cx a)) ns, ee, Get n), a)
        | One (ee, te) ->
          (match rec_fields cx te with
           | Some fs -> let k, a = field fs in One (struct_get (rec_struct cx fs) k ee, a)
           | None -> unsupported ("a field of " ^ Ty.show te))))
  | Linked.Update (e, ups) ->
    let ee, te = to_many fc (lower_any fc env false e) in
    let ns = field_locals fc cx te in
    let ups = List.map (fun (l, x) -> (l, fst (lower fc env false x))) ups in
    Many (LetM (List.map (fun (_, n, a) -> (n, vt_of cx a)) ns, ee,
                Multi (List.map (fun (l, n, _) -> match List.assoc_opt l ups with Some x -> x | None -> Get n) ns)), te)
  | Linked.ListCase (s, nil, cons) ->
    let es, ts = lower fc env false s in
    let el = (match norm cx ts with Ty.List a -> a | t -> unsupported ("a list case on " ^ Ty.show t)) in
    let sn = fresh "s" and hn = fresh "h" and tn = fresh "t" in
    local fc sn; local fc hn; local fc tn;
    let ln = lower_any fc env tail nil in
    let lc = lower_any fc (BLocal (tn, Ty.List el) :: BLocal (hn, el) :: env) tail cons in
    let ty = pick_ty cx (ty_of ln) (ty_of lc) in
    let many = rec_fields cx ty <> None in
    let pick l = fst (if many then to_many fc l else to_one fc l) in
    let cell = ref_as_non_null (Get sn) in
    let e = Let (sn, r_list, es,
                 If ((if many then results_of cx ty else [ vt_of cx ty ]), ref_is_null (Get sn), pick ln,
                     Let (hn, vt_of cx el, unbox (vt_of cx el) (struct_get t_cell 0 cell),
                          Let (tn, r_list, struct_get t_cell 1 cell, pick lc)))) in
    if many then Many (e, ty) else One (e, ty)
  | Linked.App _ -> lower_app fc env tail t
  | _ -> let e, ty = lower_one fc env t in One (e, ty)

(* the forms that are one value *)
and lower_one fc env t : ex * Ty.t =
  let cx = fc.cx in
  match t with
  | Linked.Ref h ->
    (match shape cx h with
     | SLit (e, ty) -> (e, ty)
     | SConst ty -> fc.deps := h :: !(fc.deps); (Call (gname h, []), ty)
     | SFun _ -> unsupported "a term's function used as a value"
     | SModule _ -> unsupported "a module used as a value")
  | Linked.Nat n -> (I32c n, Ty.Nat)
  | Linked.Bool b -> (I32c (if b then 1 else 0), Ty.Bool)
  | Linked.Text s -> (ArrayNewFixed (t_text, List.init (String.length s) (fun k -> I32c (Char.code s.[k]))), Ty.Text)
  | Linked.Nil -> (RefNull t_cell, Ty.List Ty.Unknown)
  | Linked.Cons (a, b) ->
    let ea, ta = lower fc env false a in
    let eb, tb = lower fc env false b in
    (struct_new t_cell [ box (vt_of cx ta) ea; eb ], (match norm cx tb with Ty.List Ty.Unknown -> Ty.List ta | t -> t))
  | Linked.Lam _ -> unsupported "a lambda used as a value"
  | Linked.Inj _ | Linked.Case _ -> unsupported "variants"
  | Linked.Hole _ | Linked.Mark _ -> unsupported "a hole or a mark"
  | Linked.Expect _ -> unsupported "a test"
  | Linked.Struct _ | Linked.Open _ -> unsupported "modules"
  | Linked.Decl _ | Linked.Alias _ -> unsupported "a type declaration"
  | Linked.Prim _ | Linked.Builtin _ -> unsupported "a primitive used as a value"
  | Linked.Free x -> unsupported ("an open name " ^ x)
  | _ -> unsupported "an expression"

and lower_app fc env tail t : lowered =
  let cx = fc.cx in
  let rec spine t args = match t with
    | Linked.App (f, a) -> spine f (a :: args)
    | Linked.TApp (f, _) | Linked.Gen (_, f) | Linked.TLam f | Linked.Asc (f, _) -> spine f args
    | f -> (f, args) in
  let head, args = spine t [] in
  (* a call of a function in the module: record arguments as their fields, a record result as its fields *)
  let call name ptys rty pre args =
    let args = List.concat (List.map2 (fun pty a ->
        match rec_fields cx pty with
        | Some _ -> [ fst (to_many fc (lower_any fc env false a)) ]
        | None -> [ fst (lower fc env false a) ]) ptys args) in
    let results = results_of cx rty in
    let e = if tail && results = fc.results then RCall (name, pre @ args) else Call (name, pre @ args) in
    if rec_fields cx rty <> None then Many (e, rty) else One (e, rty) in
  match head, args with
  | Linked.Builtin "floatLit", [ Linked.Text s ] ->
    (match Flt.parse s with Some x -> One (F64c x, Ty.Float) | None -> unsupported "a float literal")
  | Linked.Prim o, [ a; b ] ->
    let ea, ta = lower fc env false a in
    let eb, _ = lower fc env false b in
    let e, ty = (match o with
     | Prim.Add -> (i32_add ea eb, Ty.Nat) | Prim.Sub -> (i32_sub ea eb, Ty.Nat) | Prim.Mul -> (i32_mul ea eb, Ty.Nat)
     (* arbor's / and % round down: by a power of two that is exactly a shift and a mask *)
     | Prim.Div when pow2 eb > 0 -> (i32_shr ea (I32c (pow2 eb)), Ty.Nat)
     | Prim.Mod when pow2 eb >= 0 -> (i32_and ea (I32c ((1 lsl pow2 eb) - 1)), Ty.Nat)
     | Prim.Div when pow2 eb = 0 -> (ea, Ty.Nat)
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
     | Prim.Cons -> unsupported "(::) as a primitive") in
    One (e, ty)
  | Linked.Builtin b, args ->
    (match List.assoc_opt b builtins with
     | Some (f, ty) -> One (Call (f, List.map (fun a -> fst (lower fc env false a)) args), ty)
     | None -> unsupported ("the built-in #" ^ b))
  | Linked.Bound i, args ->
    (match List.nth_opt env i with
     | Some (BFun lf) when lf.arity = List.length args ->
       let caps = List.map (fun (n, ty) -> use_var fc n ty) lf.caps in
       call lf.lname lf.ptys lf.rty caps args
     | Some (BFun _) -> unsupported "a local function not applied to all its arguments"
     | Some (BInline (ptys, lbody, denv)) when List.length ptys = List.length args ->
       (* its body where it is called: the arguments bound first, as the parameters, over the
          bindings where it was defined (their locals are this function's, or captures) *)
       let rec bind ps args env = match ps, args with
         | [], [] -> lower_any fc env tail lbody
         | pty :: ps, a :: args ->
           (match lower_any fc (env_at env) false a with
            | Many (ea, ta) ->
              let ns = field_locals fc cx ta in
              map_low (fun eb -> LetM (List.map (fun (_, n, a) -> (n, vt_of cx a)) ns, ea, eb)) (bind ps args (BRec (ns, ta) :: env))
            | One (ea, ta) ->
              let n = fresh "a" in
              local fc n;
              let ty = (match norm cx ta with Ty.List Ty.Unknown -> pty | _ -> ta) in
              map_low (fun eb -> Let (n, vt_of cx ty, ea, eb)) (bind ps args (BLocal (n, ty) :: env)))
         | _ -> assert false
       (* an argument is lowered where the call is: in the call's env, not the body's *)
       and env_at _ = env in
       bind ptys args denv
     | Some (BInline _) -> unsupported "a local function not applied to all its arguments"
     | _ -> unsupported "a call of a function value")
  | Linked.Ref h, args ->
    (match shape cx h with
     | SFun (ps, r) when List.length ps = List.length args ->
       fc.deps := h :: !(fc.deps);
       call (fname h) ps r [] args
     | SFun _ -> unsupported "a term's function not applied to all its arguments"
     | _ -> unsupported "a call of a value")
  | Linked.Proj (m, l), args when (match strip m with Linked.Ref h -> (match shape cx h with SModule _ -> true | _ -> false) | _ -> false) ->
    let h = (match strip m with Linked.Ref h -> h | _ -> assert false) in
    (match shape cx h with
     | SModule fs ->
       (match List.assoc_opt l fs with
        | Some (SFun (ps, r)) when List.length ps = List.length args ->
          fc.deps := h :: !(fc.deps);
          call (fname h ^ "." ^ l) ps r [] args
        | _ -> unsupported ("a call of the module's " ^ l))
     | _ -> assert false)
  | Linked.Lam (_, _), [ a ] -> lower_any fc env tail (Linked.Let (a, (match strip head with Linked.Lam (_, b) -> b | _ -> assert false)))
  | _ -> unsupported "a call of something else"

(* a function's body, as its results say *)
and lower_body fc env rty body =
  match rec_fields fc.cx rty with
  | Some _ -> fst (to_many fc (lower_any fc env true body))
  | None -> fst (to_one fc (lower_any fc env true body))

(* lift a lambda bound by let (rec_ty None) or let rec (Some its type) *)
and lift (fc : fctx) (env : binding list) (rec_ty : Ty.t option) (e : Linked.t) : lfun =
  let cx = fc.cx in
  let ptys, body = lambdas e in
  let arity = List.length ptys in
  let lf = { lname = fresh (!current_term ^ "/f"); arity; ptys;
             rty = (match rec_ty with Some ty -> result_after cx arity ty | None -> Ty.Unknown); caps = [] } in
  let self_env = match rec_ty with Some _ -> [ BFun lf ] | None -> [] in
  let mark = List.length !(fc.out) in
  let rec attempt k =
    (* drop what an earlier attempt lifted *)
    fc.out := List.filteri (fun i _ -> i >= List.length !(fc.out) - mark) !(fc.out);
    let pnames = List.map (fun _ -> fresh "p") ptys in
    let scope = Hashtbl.create 16 in
    List.iter2 (fun n ty -> List.iter (fun x -> Hashtbl.replace scope x ()) (param_names cx n ty)) pnames ptys;
    let known = lf.rty <> Ty.Unknown in
    let inner = { cx; scope; free = []; results = (if known then results_of cx lf.rty else []); out = fc.out; deps = fc.deps } in
    let penv = List.rev (List.map2 (fun n ty -> bind_param cx n ty) pnames ptys) in
    let full = penv @ self_env @ env in
    (* an unknown result: find it first *)
    if not known then begin
      let tb = ty_of (lower_any inner full false body) in
      lf.rty <- tb;
      attempt k
    end else begin
      let eb = lower_body inner full lf.rty body in
      let caps = List.sort compare inner.free in
      if caps = List.sort compare lf.caps || k > 12 then
        fc.out := { name = lf.lname;
                    params = List.map (fun (n, ty) -> (n, vt_of cx ty)) caps @ List.concat (List.map2 (params_of cx) pnames ptys);
                    results = results_of cx lf.rty; body = eb; export = false } :: !(fc.out)
      else begin
        lf.caps <- caps;
        attempt (k + 1)
      end
    end
  in
  attempt 0;
  lf

(* ---- a term's fragment --------------------------------------------------------------------- *)

(* a value computed once, on first use: its getter and the two globals it keeps *)
let getter name v eb =
  let cache = name ^ "$c" and flag = name ^ "$k" in
  let cache_ty, init, load =
    (match v with
     | Ref (_, t) -> (Ref (true, t), RefNull t, ref_as_non_null (GGet cache))
     | I32 -> (I32, I32c 0, GGet cache)
     | F64 -> (F64, F64c 0., GGet cache)
     | _ -> unsupported "a constant of that type") in
  ({ name; params = []; results = [ v ]; body = Seq [ When (i32_eqz (GGet flag), Seq [ GSet (cache, eb); GSet (flag, I32c 1) ]); load ]; export = false },
   [ { gname = cache; gty = cache_ty; ginit = init }; { gname = flag; gty = I32; ginit = I32c 0 } ])

let fragment cx (h : Hash.t) : fragment =
  match Hashtbl.find_opt fragments h with
  | Some f -> f
  | None ->
    let m, ty = typed cx h in
    current_term := (match Hashtbl.find_opt paths h with Some p -> p | None -> Hash.short h);
    let out = ref [] and deps = ref [] and globals = ref [] in
    let new_fc results = { cx; scope = Hashtbl.create 16; free = []; results; out; deps } in
    let t, pre = prelude m [] in
    (* the module's bindings, outermost first *)
    let env =
      List.fold_left
        (fun env (k, p) ->
          match p with
          | PLet e when is_lam e -> let ptys, body = lambdas e in BInline (ptys, body, env) :: env
          | PRec (rty, e) ->
            let fc = new_fc [] in
            let lf = lift fc env (Some rty) e in
            if lf.caps <> [] then unsupported "a module function with free variables";
            BFun lf :: env
          | PLet e ->
            let fc = new_fc [] in
            let eb, tb = lower fc env false e in
            let name = gname h ^ "$" ^ string_of_int k in
            let f, gs = getter name (vt_of cx tb) eb in
            out := f :: !out; globals := gs @ !globals;
            BGlobal (name, tb) :: env)
        [] (List.mapi (fun k p -> (k, p)) (List.rev pre)) in
    (* a function at the end of the lets: a lambda, or one of them *)
    let func name ptys r t =
      let pnames = List.map (fun _ -> fresh "p") ptys in
      let scope = Hashtbl.create 16 in
      List.iter2 (fun n ty -> List.iter (fun x -> Hashtbl.replace scope x ()) (param_names cx n ty)) pnames ptys;
      let fc = { cx; scope; free = []; results = results_of cx r; out; deps } in
      let penv = List.rev (List.map2 (fun n ty -> bind_param cx n ty) pnames ptys) in
      let params = List.concat (List.map2 (params_of cx) pnames ptys) in
      let body =
        (match strip t with
         | Linked.Lam _ -> lower_body fc (penv @ env) r (snd (lambdas t))
         | Linked.Bound k ->
           (match List.nth_opt env k with
            | Some (BInline (_, body, denv)) -> lower_body fc (penv @ denv) r body
            | Some (BFun lf) -> Call (lf.lname, List.map (fun (n, _) -> Get n) params)
            | _ -> unsupported "a function of the module")
         | Linked.Ref h' -> deps := h' :: !deps; Call (fname h', List.map (fun (n, _) -> Get n) params)
         | _ -> unsupported "a function of the module") in
      if fc.free <> [] then unsupported "a term with free variables";
      out := { name; params; results = results_of cx r; body; export = false } :: !out in
    let value name t =
      let fc = new_fc [] in
      let eb, tb = lower fc env false t in
      let f, gs = getter name (vt_of cx tb) eb in
      out := f :: !out; globals := gs @ !globals in
    (match shape cx h with
     | SLit _ -> ()
     | SFun (ps, r) -> func (fname h) ps r t
     | SConst _ -> value (gname h) t
     | SModule fields ->
       let fs = (match strip t with Linked.Record fs -> fs | _ -> unsupported "a module") in
       List.iter (fun (l, fsh) ->
           let e = List.assoc l fs in
           match fsh with
           | SFun (ps, r) -> func (fname h ^ "." ^ l) ps r e
           | SConst _ -> value (gname h ^ "." ^ l) e
           | _ -> ()) fields);
    ignore ty;
    let f = { funcs = !out; globals = !globals; deps = !deps } in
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
    (* #code i t: the byte (traps out of range, where the VM is indeterminate); #fromCode n; #slice start len t, clamped *)
    fn "rt_code" [ ("i", I32); ("t", r_text) ] [ I32 ] (array_get_u t_text (g "t") (g "i"));
    fn "rt_fromCode" [ ("n", I32) ] [ r_text ] (ArrayNewFixed (t_text, [ g "n" ]));
    fn "rt_slice" [ ("a", I32); ("len", I32); ("t", r_text) ] [ r_text ]
      (Let ("n", I32, array_len (g "t"),
       Let ("s", I32, If ([ I32 ], i32_lt (g "a") (i 0), i 0, If ([ I32 ], i32_gt (g "a") (g "n"), g "n", g "a")),
       Let ("e", I32, Let ("e0", I32, i32_add (g "s") (If ([ I32 ], i32_lt (g "len") (i 0), i 0, g "len")),
                           If ([ I32 ], i32_gt (g "e0") (g "n"), g "n", g "e0")),
       Let ("r", r_text, array_new_default t_text (i32_sub (g "e") (g "s")),
            Seq [ array_copy t_text t_text (g "r") (i 0) (g "t") (g "s") (i32_sub (g "e") (g "s")); g "r" ])))));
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
      (* what a value is, to read it: 0 text, 1 an Int (boxed), 2 a Float (boxed), 3 a list cell, 4 something else *)
      fn ~export:true "kind" [ ("v", Any) ] [ I32 ]
        (If ([ I32 ], RefTest (false, t_text, g "v"), i 0, If ([ I32 ], RefTest (false, t_boxi, g "v"), i 1,
         If ([ I32 ], RefTest (false, t_boxf, g "v"), i 2, If ([ I32 ], RefTest (false, t_cell, g "v"), i 3, i 4)))));
      fn ~export:true "box_int" [ ("v", Any) ] [ I32 ] (struct_get t_boxi 0 (RefCast (false, t_boxi, g "v")));
      fn ~export:true "box_float" [ ("v", Any) ] [ F64 ] (struct_get t_boxf 0 (RefCast (false, t_boxf, g "v")));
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
    | SModule _ -> ""
    | SLit _ -> unsupported "a literal needs no module" in
  let funcs = !funcs in
  (* a module (an app): each field exported under its own name *)
  match shape cx h with
  | SModule fields ->
    let funcs = List.map (fun (f : func) ->
        match List.find_opt (fun (l, _) -> f.name = fname h ^ "." ^ l || f.name = gname h ^ "." ^ l) fields with
        | Some _ -> f
        | None -> f) funcs in
    let exports = List.filter_map (fun (l, sh) ->
        let n = (match sh with SFun _ -> fname h ^ "." ^ l | _ -> gname h ^ "." ^ l) in
        match List.find_opt (fun (f : func) -> f.name = n) funcs with
        | Some f -> Some { f with name = l; export = true; body = Call (n, List.map (fun (p, _) -> Get p) f.params) }
        | None -> None) fields in
    emit_module ~globals:!globals (all_types ()) (List.map loop_self (rt @ funcs @ exports))
  | _ ->
  (* the entry, exported as main (a record result made a struct) *)
  let entry = List.find (fun (f : func) -> f.name = main) funcs in
  let ret = (match shape cx h with SFun (_, r) -> r | SConst ty -> ty | SLit (_, ty) -> ty | SModule _ -> Ty.Unknown) in
  let body = Call (main, List.map (fun (n, _) -> Get n) entry.params) in
  let body, results =
    (match shape cx h, rec_fields cx ret with
     | SFun _, Some fs ->
       let ns = List.mapi (fun k (_, a) -> ("m" ^ string_of_int k, vt_of cx a)) fs in
       (LetM (ns, body, struct_new (rec_struct cx fs) (List.map (fun (n, _) -> Get n) ns)), [ Ref (false, rec_struct cx fs) ])
     | _ -> (body, entry.results)) in
  let funcs = funcs @ [ { name = "main"; params = entry.params; results; body; export = true } ] in
  emit_module ~globals:!globals (all_types ()) (List.map loop_self (rt @ funcs))
