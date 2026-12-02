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
let key_of_index : (int, key) Hashtbl.t = Hashtbl.create 64
let intern (k : key) (mk : int -> comp) : int =
  match Hashtbl.find_opt type_index k with
  | Some i -> i
  | None ->
    let i = List.length !type_list in
    Hashtbl.replace type_index k i;
    Hashtbl.replace key_of_index i k;
    type_list := Struct [] :: !type_list;           (* a placeholder, so the comp may refer to i *)
    let c = mk i in
    type_list := List.mapi (fun j x -> if j = 0 then c else x) !type_list;
    i
let all_types () = List.rev !type_list

let t_cf = intern (KName "cf") (fun _ -> Array (V F32, true))
let t_ci = intern (KName "ci") (fun _ -> Array (V I32, true))
let t_sf = intern (KName "sf") (fun _ -> Array (V (Ref (false, t_cf)), true))
let t_si = intern (KName "si") (fun _ -> Array (V (Ref (false, t_ci)), true))
(* an array: its length, its chunks, and its stamp (0 until a picture's key asks which array it is: then a number no other array has) *)
let t_floats = intern (KName "floats") (fun _ -> Struct [ (V I32, false); (V (Ref (false, t_sf)), false); (V I32, true) ])
let t_ints = intern (KName "ints") (fun _ -> Struct [ (V I32, false); (V (Ref (false, t_si)), false); (V I32, true) ])
let t_cell = intern (KName "cell") (fun i -> Struct [ (V Any, false); (V (Ref (true, i)), false) ])
let t_boxi = intern (KName "boxi") (fun _ -> Struct [ (V I32, false) ])
let t_boxf = intern (KName "boxf") (fun _ -> Struct [ (V F64, false) ])
let t_text = intern (KName "text") (fun _ -> Array (I8, true))
let rec_type (fs : (string * vt) list) = intern (KRec fs) (fun _ -> Struct (List.map (fun (_, v) -> (V v, false)) fs))
(* closures: code taking (env, arg) to a result, all as anyref; and its key: a function of the env to a
   64-bit hash of the code's identity and what it captured (a picture's key: the host keeps a picture by
   it, so two closures with one key paint one picture); a variant: its tag and payload *)
let t_fty = intern (KName "fty") (fun _ -> Func ([ Any; Any ], [ Any ]))
let t_kty = intern (KName "kty") (fun _ -> Func ([ Any ], [ I64 ]))
let t_clo = intern (KName "clo") (fun _ -> Struct [ (V (Ref (false, t_fty)), false); (V Any, false); (V (Ref (false, t_kty)), false) ])
let t_var = intern (KName "var") (fun _ -> Struct [ (V I32, false); (V Any, false) ])
let t_unit = rec_type []
let env_type n = intern (KName ("env" ^ string_of_int n)) (fun _ -> Struct (List.init n (fun _ -> (V Any, false))))
let r_clo = Ref (false, t_clo) and r_var = Ref (false, t_var)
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
  | Ty.Arrow _ -> r_clo
  | Ty.Data _ | Ty.Variant _ -> r_var
  | t -> unsupported ("a value of type " ^ Ty.show t)

(* how a declaration's field is stored: a type variable as anyref (boxed), else as its type *)
(* a constructor field as stored: a parameter is any; the declared type itself (a recursive field, HRec) is a variant like any other *)
let storage_vt cx (t : Ty.t) = match t with Ty.Var _ -> Any | Ty.Data ((Ty.HRec | Ty.HSelf), _) -> r_var | _ -> vt_of cx t

let box v e = match v with
  | I32 -> struct_new t_boxi [ e ] | F64 -> struct_new t_boxf [ e ] | _ -> e
let unbox v e = match v with
  | I32 -> struct_get t_boxi 0 (RefCast (false, t_boxi, e))
  | F64 -> struct_get t_boxf 0 (RefCast (false, t_boxf, e))
  | Ref (null, t) -> RefCast (null, t, e)
  | Any -> e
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

(* a declaration's constructors (sorted by name, as the store keeps them), if h is one *)
let decl cx h = Pipeline.decl_of cx.st h
let ctor_index cs l =
  let rec go k = function [] -> unsupported ("no constructor " ^ l) | (x, fts) :: rest -> if x = l then (k, fts) else go (k + 1) rest in
  go 0 cs
let is_ctor cx t = match strip t with Linked.Proj (r, _) -> (match strip r with Linked.Ref h -> decl cx h <> None | _ -> false) | _ -> false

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
    ("slice", ("rt_slice", Ty.Text)); ("floatHi", ("rt_floatHi", Ty.Nat)); ("floatLo", ("rt_floatLo", Ty.Nat));
    ("floatOfWords", ("rt_floatOfWords", Ty.Float)) ]

(* k when e is the constant 2^k (k >= 0); -1 otherwise *)
let pow2 (e : ex) = match e with
  | I32c n when n > 0 && n land (n - 1) = 0 -> let rec lg k = if 1 lsl k = n then k else lg (k + 1) in lg 0
  | _ -> -1

let pick_ty cx ta tb = match norm cx ta with Ty.List Ty.Unknown -> tb | _ -> ta

(* structural ==, by type: a function generated once per type (lists and records of what has
   == itself); kept for the session and added to every module *)
let eq_funcs : (string, func) Hashtbl.t = Hashtbl.create 16

let rec eq_expr cx (ty : Ty.t) (a : ex) (b : ex) : ex =
  match norm cx ty with
  | Ty.Nat | Ty.Bool -> i32_eq a b
  | Ty.Float -> Call ("rt_feq", [ a; b ])
  | Ty.Text -> Call ("rt_teq", [ a; b ])
  | Ty.List _ | Ty.Record _ as t -> Call (eq_fn cx t, [ a; b ])
  | t -> unsupported ("== on " ^ Ty.show t)

and eq_fn cx (t : Ty.t) : string =
  let key = "eq_" ^ string_of_int (Hashtbl.hash (Ty.show t)) ^ "_" ^ string_of_int (String.length (Ty.show t)) in
  if not (Hashtbl.mem eq_funcs key) then begin
    Hashtbl.replace eq_funcs key { name = key; params = []; results = []; body = Nop; export = false };   (* for recursion *)
    let f =
      (match t with
       | Ty.List el ->
         let v = vt_of cx el in
         let x = ref_as_non_null (Get "a") and y = ref_as_non_null (Get "b") in
         { name = key; params = [ ("a", r_list); ("b", r_list) ]; results = [ I32 ];
           body = If ([ I32 ], ref_is_null (Get "a"), ref_is_null (Get "b"),
                      If ([ I32 ], ref_is_null (Get "b"), I32c 0,
                          If ([ I32 ], eq_expr cx el (unbox v (struct_get t_cell 0 x)) (unbox v (struct_get t_cell 0 y)),
                              RCall (key, [ struct_get t_cell 1 x; struct_get t_cell 1 y ]), I32c 0)));
           export = false }
       | Ty.Record fs ->
         let st = rec_struct cx fs in
         { name = key; params = [ ("a", Ref (false, st)); ("b", Ref (false, st)) ]; results = [ I32 ];
           body = List.fold_right (fun (k, (_, a)) acc -> If ([ I32 ], eq_expr cx a (struct_get st k (Get "a")) (struct_get st k (Get "b")), acc, I32c 0))
               (List.mapi (fun k x -> (k, x)) fs) (I32c 1);
           export = false }
       | _ -> assert false) in
    Hashtbl.replace eq_funcs key f
  end;
  key

(* ---- a closure's key: what it captured, hashed by type ----------------------------------------
   numbers and truth by their bits, text by its bytes, lists, records and variants by what is in them,
   a captured function by its own key, an array by its stamp (arrays are values: the same array is the
   same contents; an equal one made again is a new stamp, a picture painted again, never a wrong one). *)
let i64_xor a b = Op (0x85, [ a; b ])
let i64_mul a b = Op (0x7e, [ a; b ])
let i64_add a b = Op (0x7c, [ a; b ])
let i64_shl a b = Op (0x86, [ a; b ])
let i64_ext a = Op (0xac, [ a ])
let fnv_prime = i64_add (I64c 0x1b3) (i64_shl (I64c 1) (I64c 40))
let mix h x = i64_mul (i64_xor h x) fnv_prime

let rec hash_expr cx (ty : Ty.t) (v : ex) : ex =
  match norm cx ty with
  | Ty.Nat | Ty.Bool -> i64_ext v
  | Ty.Float -> i64_of_f64_bits v
  | Ty.Text -> Call ("rt_thash", [ v; I64c 0x2325 ])
  | Ty.Ints -> Call ("rt_istamp", [ v ])
  | Ty.Floats -> Call ("rt_fstamp", [ v ])
  | Ty.Arrow _ -> Call ("rt_ckey", [ v ])
  | Ty.Record [] -> I64c 1
  | Ty.List _ -> Call (hash_fn cx (norm cx ty), [ v; I64c 5 ])
  | Ty.Record _ | Ty.Data _ as t -> Call (hash_fn cx t, [ v ])
  (* a value of a generic type (a type variable): its bits cannot be told apart here, so a key that would count
     on it refuses: asking the key traps (the host reports it), never a picture shared by two that differ *)
  | _ -> Unreachable

and hash_fn cx (t : Ty.t) : string =
  let key = "hsh_" ^ string_of_int (Hashtbl.hash (Ty.show t)) ^ "_" ^ string_of_int (String.length (Ty.show t)) in
  if not (Hashtbl.mem eq_funcs key) then begin
    Hashtbl.replace eq_funcs key { name = key; params = []; results = []; body = Nop; export = false };
    let f =
      (match t with
       | Ty.List el ->
         let v = vt_of cx el in
         { name = key; params = [ ("l", r_list); ("h", I64) ]; results = [ I64 ];
           body = If ([ I64 ], ref_is_null (Get "l"), Get "h",
                      RCall (key, [ struct_get t_cell 1 (ref_as_non_null (Get "l"));
                                    mix (Get "h") (hash_expr cx el (unbox v (struct_get t_cell 0 (ref_as_non_null (Get "l"))))) ]));
           export = false }
       | Ty.Record fs ->
         let st = rec_struct cx fs in
         { name = key; params = [ ("r", Ref (false, st)) ]; results = [ I64 ];
           body = List.fold_left (fun acc (k, (_, a)) -> mix acc (hash_expr cx a (struct_get st k (Get "r")))) (I64c 7) (List.mapi (fun k x -> (k, x)) fs);
           export = false }
       | Ty.Data (Ty.HRef h, _) ->
         let _, cs = (match decl cx h with Some d -> d | None -> unsupported "hashing an undeclared type") in
         let inst = (match Check.expose cx.cctx t with Ty.Variant v -> v | _ -> []) in
         let arms = List.mapi (fun k (l, fts) ->
             let ifs = (match List.assoc_opt l inst with Some p -> (match norm cx p with Ty.Record fs -> fs | _ -> []) | None -> []) in
             let pt = rec_type (List.mapi (fun j ft -> ("_" ^ string_of_int j, storage_vt cx ft)) fts) in
             let body = List.fold_left (fun acc (j, ft) ->
                 let ity = (match List.assoc_opt ("_" ^ string_of_int j) ifs with Some t -> t | None -> Ty.Unknown) in
                 let raw = struct_get pt j (RefCast (false, pt, struct_get t_var 1 (Get "v"))) in
                 mix acc (hash_expr cx ity (match storage_vt cx ft with Any -> unbox (vt_of cx ity) raw | _ -> raw)))
                 (I64c (k + 11)) (List.mapi (fun j ft -> (j, ft)) fts) in
             (k, body)) cs in
         { name = key; params = [ ("v", r_var) ]; results = [ I64 ];
           body = List.fold_right (fun (k, body) acc -> If ([ I64 ], i32_eq (struct_get t_var 0 (Get "v")) (I32c k), body, acc)) arms (I64c 0);
           export = false }
       | _ -> { name = key; params = [ ("v", Any) ]; results = [ I64 ]; body = Unreachable; export = false }) in
    Hashtbl.replace eq_funcs key f
  end;
  key

let app_of f args = List.fold_left (fun acc a -> Linked.App (acc, a)) f args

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
     | Some (BFun lf) -> let e, ty = eta fc env lf.ptys (fun n args -> app_of (Linked.Bound (i + n)) args) in One (e, ty)
     | Some (BInline (ptys, _, _)) -> let e, ty = eta fc env ptys (fun n args -> app_of (Linked.Bound (i + n)) args) in One (e, ty)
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
     | Linked.Ref h when decl cx h <> None ->
       let _, cs = Option.get (decl cx h) in
       let _, fts = ctor_index cs l in
       if fts = [] then (let e, ty = construct fc env h l [] in One (e, ty))
       else (let e, ty = eta fc env fts (fun _ args -> app_of t args) in One (e, ty))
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
  | Linked.Case (s, arms) -> lower_case fc env tail s arms
  | _ -> let e, ty = lower_one fc env t in One (e, ty)

(* the forms that are one value *)
and lower_one fc env t : ex * Ty.t =
  let cx = fc.cx in
  match t with
  | Linked.Ref h ->
    (match shape cx h with
     | SLit (e, ty) -> (e, ty)
     | SConst ty -> fc.deps := h :: !(fc.deps); (Call (gname h, []), ty)
     | SFun (ps, _) -> eta fc env ps (fun _ args -> app_of (Linked.Ref h) args)
     | SModule _ -> unsupported "a module used as a value")
  | Linked.Nat n -> (I32c n, Ty.Nat)
  | Linked.Bool b -> (I32c (if b then 1 else 0), Ty.Bool)
  | Linked.Text s -> (ArrayNewFixed (t_text, List.init (String.length s) (fun k -> I32c (Char.code s.[k]))), Ty.Text)
  | Linked.Nil -> (RefNull t_cell, Ty.List Ty.Unknown)
  | Linked.Cons (a, b) ->
    let ea, ta = lower fc env false a in
    let eb, tb = lower fc env false b in
    (struct_new t_cell [ box (vt_of cx ta) ea; eb ], (match norm cx tb with Ty.List Ty.Unknown -> Ty.List ta | t -> t))
  | Linked.Lam _ -> closure fc env t
  | Linked.Inj _ | Linked.Case _ -> unsupported "structural variants"
  | Linked.Hole _ | Linked.Mark _ -> unsupported "a hole or a mark"
  | Linked.Expect _ -> unsupported "a test"
  | Linked.Struct _ | Linked.Open _ -> unsupported "modules"
  | Linked.Decl _ | Linked.Alias _ -> unsupported "a type declaration"
  | Linked.Prim _ | Linked.Builtin _ -> unsupported "a primitive used as a value"
  | Linked.Free x -> unsupported ("an open name " ^ x)
  | t -> unsupported ("the expression " ^ (let x = Linked.show t in if String.length x > 80 then String.sub x 0 80 ^ "…" else x))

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
       (eq_expr cx ta ea eb, Ty.Bool)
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
     | Some (BFun lf) when lf.arity < List.length args ->
       let caps = List.map (fun (n, ty) -> use_var fc n ty) lf.caps in
       let first = List.filteri (fun k _ -> k < lf.arity) args and rest = List.filteri (fun k _ -> k >= lf.arity) args in
       let r = (match call lf.lname lf.ptys lf.rty caps first with One (e, t) -> (e, t) | m -> to_one fc m) in
       apply_value fc env r rest
     | Some (BFun _) -> apply_value fc env (to_one fc (lower_any fc env false head)) args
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
     | Some (BInline _) -> apply_value fc env (to_one fc (lower_any fc env false head)) args
     | _ -> apply_value fc env (to_one fc (lower_any fc env false head)) args)
  | Linked.Ref h, args ->
    (match shape cx h with
     | SFun (ps, r) when List.length ps = List.length args ->
       fc.deps := h :: !(fc.deps);
       call (fname h) ps r [] args
     | SFun (ps, r) when List.length ps < List.length args ->
       fc.deps := h :: !(fc.deps);
       let n = List.length ps in
       let first = List.filteri (fun k _ -> k < n) args and rest = List.filteri (fun k _ -> k >= n) args in
       let res = (match call (fname h) ps r [] first with One (e, t) -> (e, t) | m -> to_one fc m) in
       apply_value fc env res rest
     | _ -> apply_value fc env (to_one fc (lower_any fc env false head)) args)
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
  | Linked.Proj (r, l), args when is_ctor cx head ->
    let h = (match strip r with Linked.Ref h -> h | _ -> assert false) in
    let _, cs = Option.get (decl cx h) in
    let _, fts = ctor_index cs l in
    if List.length args = List.length fts then (let e, ty = construct fc env h l args in One (e, ty))
    else apply_value fc env (to_one fc (lower_any fc env false head)) args
  | Linked.Lam (_, _), [ a ] -> lower_any fc env tail (Linked.Let (a, (match strip head with Linked.Lam (_, b) -> b | _ -> assert false)))
  | _ -> apply_value fc env (to_one fc (lower_any fc env false head)) args

(* apply a function value (a closure) to arguments, one at a time *)
and apply_value fc env ((fe, fty) : ex * Ty.t) (args : Linked.t list) : lowered =
  let cx = fc.cx in
  match args with
  | [] -> (match rec_fields cx fty with Some _ -> Many (fst (to_many fc (One (fe, fty))), fty) | None -> One (fe, fty))
  | a :: rest ->
    (match norm cx fty with
     | Ty.Arrow (pa, r) ->
       let ea, _ = lower fc env false a in
       let c = fresh "c" in
       local fc c;
       let call = Let (c, r_clo, fe, CallRef (t_fty, [ struct_get t_clo 1 (Get c); box (vt_of cx pa) ea; struct_get t_clo 0 (Get c) ])) in
       apply_value fc env (unbox (vt_of cx r) call, r) rest
     | t -> unsupported ("a call of a value of type " ^ Ty.show t))

(* a lambda as a value: a closure. Its code takes (env, arg) as anyref and returns anyref; what
   it uses from outside is captured in its environment (boxed) *)
and closure fc env (t : Linked.t) : ex * Ty.t =
  let cx = fc.cx in
  match strip t with
  | Linked.Lam (Some pty, body) ->
    let name = fresh (!current_term ^ "/clo") in
    let xn = fresh "x" in
    let scope = Hashtbl.create 16 in
    List.iter (fun n -> Hashtbl.replace scope n ()) [ xn; "envp"; "argp" ];
    let inner = { cx; scope; free = []; results = [ Any ]; out = fc.out; deps = fc.deps } in
    let eb, tb = lower inner (BLocal (xn, pty) :: env) false body in
    let caps = List.rev inner.free in
    let envt = env_type (List.length caps) in
    let code =
      List.fold_right (fun (k, (n, ty)) acc ->
          Let (n, vt_of cx ty, unbox (vt_of cx ty) (struct_get envt k (RefCast (false, envt, Get "envp"))), acc))
        (List.mapi (fun k c -> (k, c)) caps)
        (Let (xn, vt_of cx pty, unbox (vt_of cx pty) (Get "argp"), box (vt_of cx tb) eb)) in
    fc.out := { name; params = [ ("envp", Any); ("argp", Any) ]; results = [ Any ]; body = code; export = false } :: !(fc.out);
    (* its key: the code's identity, then each capture. The identity is the lambda itself (a digest of its body and
       its captures' types, 56 bits), not its name here: a local function inlined at two places makes two copies of
       its lambdas, one code *)
    let kname = name ^ "_key" in
    let d = Digest.string (Marshal.to_string (body, List.map (fun (_, ty) -> Ty.show (norm cx ty)) caps) []) in
    let part k = Char.code d.[k] lor (Char.code d.[k + 1] lsl 8) lor (Char.code d.[k + 2] lsl 16) lor (Char.code d.[k + 3] lsl 24) in
    let code_id = i64_add (I64c (part 0 land 0xfffffff)) (i64_shl (I64c (part 4 land 0xfffffff)) (I64c 28)) in
    let kbody = List.fold_left (fun acc (k, (_, ty)) ->
        mix acc (hash_expr cx ty (unbox (vt_of cx ty) (struct_get envt k (RefCast (false, envt, Get "envp"))))))
        code_id (List.mapi (fun k c -> (k, c)) caps) in
    fc.out := { name = kname; params = [ ("envp", Any) ]; results = [ I64 ]; body = kbody; export = false } :: !(fc.out);
    (struct_new t_clo [ RefFunc name; struct_new envt (List.map (fun (n, ty) -> box (vt_of cx ty) (use_var fc n ty)) caps); RefFunc kname ],
     Ty.Arrow (pty, tb))
  | Linked.Lam (None, _) -> unsupported "a lambda with no parameter type"
  | _ -> unsupported "not a lambda"

(* a function used as a value: \x1 … xn. f x1 … xn, as a closure *)
and eta fc env (ptys : Ty.t list) (mk : int -> Linked.t list -> Linked.t) : ex * Ty.t =
  let n = List.length ptys in
  let args = List.init n (fun k -> Linked.Bound (n - 1 - k)) in
  let body = mk n args in
  closure fc env (List.fold_right (fun p acc -> Linked.Lam (Some p, acc)) ptys body)

(* a constructor applied to all its fields: the variant {tag, payload} *)
and construct fc env h l (args : Linked.t list) : ex * Ty.t =
  let cx = fc.cx in
  let n, cs = Option.get (decl cx h) in
  let k, fts = ctor_index cs l in
  let payload =
    if fts = [] then RefNull t_unit
    else begin
      let pt = rec_type (List.mapi (fun j ft -> ("_" ^ string_of_int j, storage_vt cx ft)) fts) in
      struct_new pt (List.map2 (fun ft a ->
          let ea, ta = lower fc env false a in
          match storage_vt cx ft with Any -> box (vt_of cx ta) ea | _ -> ea) fts args)
    end in
  (struct_new t_var [ I32c k; payload ], Ty.Data (Ty.HRef h, List.init n (fun _ -> Ty.Unknown)))

(* case on a declared type: the tag chooses the arm; the arm sees the payload's fields *)
and lower_case fc env tail s arms : lowered =
  let cx = fc.cx in
  let es, ts = lower fc env false s in
  let h, args = (match norm cx ts with Ty.Data (Ty.HRef h, args) -> (h, args) | t -> unsupported ("a case on " ^ Ty.show t)) in
  let _, cs = (match decl cx h with Some d -> d | None -> unsupported "a case on a type that is not declared") in
  let inst = (match Check.expose cx.cctx (Ty.Data (Ty.HRef h, args)) with Ty.Variant v -> v | _ -> []) in
  let sn = fresh "sv" in
  local fc sn;
  let arm (l, b) =
    if l = "_" then (l, lower_any fc (BLocal (sn, ts) :: env) tail b)
    else begin
      let k, fts = ctor_index cs l in
      let ifs = (match List.assoc_opt l inst with Some p -> (match norm cx p with Ty.Record fs -> fs | _ -> []) | None -> []) in
      let ns = List.mapi (fun j _ -> let lab = "_" ^ string_of_int j in (lab, fresh ("f" ^ string_of_int j ^ "_"),
                                                                       (match List.assoc_opt lab ifs with Some t -> t | None -> Ty.Unknown))) fts in
      List.iter (fun (_, n, _) -> local fc n) ns;
      let lb = lower_any fc (BRec (ns, Ty.Record (List.map (fun (l, _, t) -> (l, t)) ns)) :: env) tail b in
      let pt = rec_type (List.mapi (fun j ft -> ("_" ^ string_of_int j, storage_vt cx ft)) fts) in
      let unpack body =
        if fts = [] then body
        else
          List.fold_right (fun (j, ((_, n, ity), ft)) acc ->
              let raw = struct_get pt j (RefCast (false, pt, struct_get t_var 1 (Get sn))) in
              Let (n, vt_of cx ity, (match storage_vt cx ft with Any -> unbox (vt_of cx ity) raw | _ -> raw), acc))
            (List.mapi (fun j x -> (j, x)) (List.combine ns fts)) body in
      ignore k;
      (l, map_low unpack lb)
    end in
  let lowered = List.map arm arms in
  let ty = List.fold_left (fun acc (_, l) -> match acc with Some t -> Some t | None ->
      (match norm cx (ty_of l) with Ty.Unknown | Ty.List Ty.Unknown -> None | _ -> Some (ty_of l))) None lowered in
  let ty = (match ty with Some t -> t | None -> (match lowered with (_, l) :: _ -> ty_of l | [] -> unsupported "an empty case")) in
  let many = rec_fields cx ty <> None in
  let pick l = fst (if many then to_many fc l else to_one fc l) in
  let results = if many then results_of cx ty else [ vt_of cx ty ] in
  let wild = List.assoc_opt "_" lowered in
  let named = List.filter (fun (l, _) -> l <> "_") lowered in
  let default = (match wild with Some l -> pick l | None -> Unreachable) in
  let chain = List.fold_right (fun (l, lw) acc ->
      let k, _ = ctor_index cs l in
      If (results, i32_eq (struct_get t_var 0 (Get sn)) (I32c k), pick lw, acc)) named default in
  let e = Let (sn, r_var, es, chain) in
  if many then Many (e, ty) else One (e, ty)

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

(* ---- fragments kept across sessions ------------------------------------------------------

   A fragment is a function of its term's hash (and of this compiler): kept on disk under that
   hash, with the keys of the types it was numbered by, it is loaded instead of compiled, its type
   indices mapped into this session's (Wasm.map_types). Set cache_dir to use it. *)
let cache_dir : string option ref = ref None
(* the compiler's own identity: a digest of the running program, so a rebuilt compiler (whose
   IR may differ: Marshal is not type-safe, and a fragment of an older IR read back as this one's
   is garbage) never loads an older one's fragments *)
let compiler_version_ = lazy (try "towasm-" ^ String.sub (Digest.to_hex (Digest.file Sys.executable_name)) 0 12 with _ -> "towasm-?")
let cache_hits = ref 0 and cache_misses = ref 0

let intern_key (k : key) : int =
  match k with
  | KName n when Hashtbl.mem type_index k -> ignore n; Hashtbl.find type_index k
  | KName n when String.length n > 3 && String.sub n 0 3 = "env" -> env_type (int_of_string (String.sub n 3 (String.length n - 3)))
  | KName n -> unsupported ("a cached fragment's unknown type " ^ n)
  | KRec fs -> rec_type fs

let cache_file h = Option.map (fun d -> Filename.concat d (Lazy.force compiler_version_ ^ "-" ^ h)) !cache_dir

let load_cached (h : Hash.t) : fragment option =
  match cache_file h with
  | Some file when Sys.file_exists file ->
    (try
       let ic = open_in_bin file in
       let (keys : (int * key) list), (f : fragment) = Marshal.from_channel ic in
       close_in ic;
       (* old index -> this session's: a record's fields refer to types too, so map them first *)
       let memo = Hashtbl.create 16 in
       let rec remap old =
         match Hashtbl.find_opt memo old with
         | Some i -> i
         | None ->
           let k = (match List.assoc_opt old keys with Some k -> k | None -> raise Not_found) in
           let k = (match k with KRec fs -> KRec (List.map (fun (l, v) -> (l, map_vt remap v)) fs) | k -> k) in
           let i = intern_key k in
           Hashtbl.replace memo old i; i in
       let f = { f with funcs = List.map (map_func_types remap) f.funcs;
                        globals = List.map (fun g -> { g with gty = map_vt remap g.gty; ginit = map_types remap g.ginit }) f.globals } in
       incr cache_hits;
       Some f
     with _ -> None)
  | _ -> None

(* the session's shared functions (structural ==) a fragment calls, with what they call *)
let rec calls acc (e : ex) : string list =
  match e with
  | Call (n, es) | RCall (n, es) -> List.fold_left calls (n :: acc) es
  | Op (_, es) | GC (_, _, es) | Seq es | Multi es | CallRef (_, es) | ArrayNewFixed (_, es) | Continue (_, es) -> List.fold_left calls acc es
  | If (_, a, b, c) -> calls (calls (calls acc a) b) c
  | When (a, b) | Let (_, _, a, b) | LetM (_, a, b) | Store (_, _, a, b) | TableSet (_, a, b) | TableGrow (_, a, b) -> calls (calls acc a) b
  | Set (_, a) | Loop (_, a) | Load (_, _, a) | MemGrow a | TableGet (_, a) | RefCast (_, _, a) | RefTest (_, _, a) | GSet (_, a) | Drop a -> calls acc a
  | _ -> acc

let shared_used (f : fragment) : func list =
  let seen = Hashtbl.create 8 in
  let rec go acc names =
    List.fold_left (fun acc n ->
        match Hashtbl.find_opt eq_funcs n with
        | Some ef when not (Hashtbl.mem seen n) -> Hashtbl.replace seen n (); go (ef :: acc) (calls [] ef.body)
        | _ -> acc) acc names in
  go [] (List.concat_map (fun (fn : func) -> calls [] fn.body) f.funcs)

let save_cached (h : Hash.t) (f : fragment) =
  let f = { f with funcs = f.funcs @ shared_used f } in
  match cache_file h with
  | Some file ->
    (try
       (match !cache_dir with Some d when not (Sys.file_exists d) -> Sys.mkdir d 0o755 | _ -> ());
       let keys = Hashtbl.fold (fun i k acc -> (i, k) :: acc) key_of_index [] in
       let oc = open_out_bin file in
       Marshal.to_channel oc (keys, f) [];
       close_out oc
     with _ -> ())
  | None -> ()

let fragment cx (h : Hash.t) : fragment =
  match Hashtbl.find_opt fragments h with
  | Some f -> f
  | None ->
  match load_cached h with
  | Some f -> Hashtbl.replace fragments h f; f
  | None ->
    incr cache_misses;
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
    save_cached h f;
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
              Seq [ Call ("rt_fill_" ^ name, [ g "s"; i 0; g "k"; g "n"; g "x" ]); struct_new t_arr [ g "n"; g "s"; i 0 ] ]))) ] in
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
                    struct_new t_arr [ struct_get t_arr 0 (g "a"); g "ns"; i 0 ] ])))))) ] in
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
  (* a picture's key: text's bytes; an array's stamp (given the first time asked); a closure's own key *)
  let keys =
    [ fn "rt_thash" [ ("t", r_text); ("h", I64) ] [ I64 ] (Call ("rt_thash_go", [ g "t"; i 0; mix (g "h") (i64_ext (array_len (g "t"))) ]));
      fn "rt_thash_go" [ ("t", r_text); ("k", I32); ("h", I64) ] [ I64 ]
        (If ([ I64 ], i32_ge (g "k") (array_len (g "t")), g "h",
             RCall ("rt_thash_go", [ g "t"; i32_add (g "k") (i 1); mix (g "h") (i64_ext (array_get_u t_text (g "t") (g "k"))) ])));
      fn "rt_ckey" [ ("f", Any) ] [ I64 ]
        (Let ("c", Ref (false, t_clo), RefCast (false, t_clo, g "f"), CallRef (t_kty, [ struct_get t_clo 1 (g "c"); struct_get t_clo 2 (g "c") ])));
      fn ~export:true "pic_key" [ ("f", Any) ] [ I64 ] (Call ("rt_ckey", [ g "f" ])) ]
    @ List.map (fun (n, t) ->
        fn ("rt_" ^ n ^ "stamp") [ ("a", Ref (false, t)) ] [ I64 ]
          (Seq [ When (i32_eqz (struct_get t 2 (g "a")),
                       Seq [ GSet ("stamps", i32_add (GGet "stamps") (i 1)); GC (0x05, [ t; 2 ], [ g "a"; GGet "stamps" ]) ]);
                 i64_ext (struct_get t 2 (g "a")) ])) [ ("i", t_ints); ("f", t_floats) ] in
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
    (* i32.wrap_i64 of the bits, and of the bits shifted right 32 (unsigned) *)
    fn "rt_floatLo" [ ("x", F64) ] [ I32 ] (Op (0xa7, [ i64_of_f64_bits (g "x") ]));
    fn "rt_floatHi" [ ("x", F64) ] [ I32 ] (Op (0xa7, [ Op (0x88, [ i64_of_f64_bits (g "x"); I64c 32 ]) ]));
    (* f64.reinterpret_i64 of (hi, as unsigned, shifted left 32) or lo, as unsigned *)
    fn "rt_floatOfWords" [ ("hi", I32); ("lo", I32) ] [ F64 ]
      (Op (0xbf, [ Op (0x84, [ Op (0x86, [ Op (0xad, [ g "hi" ]); I64c 32 ]); Op (0xad, [ g "lo" ]) ]) ]));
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
  @ keys
  @ teq @ show_int
  (* what a host needs to read a result: lists and text *)
  @ [ fn ~export:true "list_is_null" [ ("l", r_list) ] [ I32 ] (ref_is_null (g "l"));
      fn ~export:true "list_head" [ ("l", r_list) ] [ Any ] (struct_get t_cell 0 (ref_as_non_null (g "l")));
      fn ~export:true "list_tail" [ ("l", r_list) ] [ r_list ] (struct_get t_cell 1 (ref_as_non_null (g "l")));
      (* what a value is, to read it: 0 text, 1 an Int (boxed), 2 a Float (boxed), 3 a list cell, 5 Ints, 6 Floats, 4 something else *)
      fn ~export:true "kind" [ ("v", Any) ] [ I32 ]
        (If ([ I32 ], RefTest (false, t_text, g "v"), i 0, If ([ I32 ], RefTest (false, t_boxi, g "v"), i 1,
         If ([ I32 ], RefTest (false, t_boxf, g "v"), i 2, If ([ I32 ], RefTest (false, t_cell, g "v"), i 3,
         If ([ I32 ], RefTest (false, t_ints, g "v"), i 5, If ([ I32 ], RefTest (false, t_floats, g "v"), i 6, i 4)))))));
      (* 5 Ints, 6 Floats: read element by element (a host comparing a built world, or drawing from one) *)
      fn ~export:true "ints_length" [ ("v", Any) ] [ I32 ] (struct_get t_ints 0 (RefCast (false, t_ints, g "v")));
      fn ~export:true "ints_get" [ ("v", Any); ("k", I32) ] [ I32 ] (chunk_i (RefCast (false, t_ints, g "v")) (g "k"));
      fn ~export:true "floats_length" [ ("v", Any) ] [ I32 ] (struct_get t_floats 0 (RefCast (false, t_floats, g "v")));
      fn ~export:true "floats_get" [ ("v", Any); ("k", I32) ] [ F64 ] (f64_promote (chunk_f (RefCast (false, t_floats, g "v")) (g "k")));
      fn ~export:true "box_int" [ ("v", Any) ] [ I32 ] (struct_get t_boxi 0 (RefCast (false, t_boxi, g "v")));
      fn ~export:true "box_float" [ ("v", Any) ] [ F64 ] (struct_get t_boxf 0 (RefCast (false, t_boxf, g "v")));
      fn ~export:true "text_length" [ ("t", Any) ] [ I32 ] (array_len (RefCast (false, t_text, g "t")));
      fn ~export:true "text_byte" [ ("t", Any); ("k", I32) ] [ I32 ] (array_get_u t_text (RefCast (false, t_text, g "t")) (g "k"));
      (* and to give one a list of Floats (a check handing in a long series, too long to write as a term) *)
      fn ~export:true "list_nil" [] [ r_list ] (RefNull t_cell);
      fn ~export:true "list_cons_float" [ ("x", F64); ("l", r_list) ] [ r_list ] (struct_new t_cell [ struct_new t_boxf [ g "x" ]; g "l" ]) ]


(* ---- the host bridge: values written to linear memory -------------------------------------

   A host (the play page) cannot read a struct of a compiled module, and calling in for every
   field costs more than the work (Matthew's measurement for compiled Hazel). So an app's view
   and subscriptions are written out, type by type, as a flat stream of 8-byte slots in the
   module's memory: a number as one f64; text as its length, then its bytes (padded to 8); a
   list as its count, then its elements; a record its fields in label order; a declared type
   its tag (constructors sorted by name), then its fields. A value of the app's message type, and
   a function, is a handle: its index in a table the host reads it back from (Wasmview decodes;
   the host keeps it as a foreign value and only ever passes it back). *)

(* a type's name in export names: FNV-1a of its printed form, in Int32 so it is the same natively and
   under js_of_ocaml (the decoder on the page computes it too) *)
let type_key cx (t : Ty.t) =
  let x = Ty.show (norm cx t) in
  let h = ref 0x811c9dc5l in
  String.iter (fun c -> h := Int32.mul (Int32.logxor !h (Int32.of_int (Char.code c))) 0x01000193l) x;
  Printf.sprintf "%08lx_%d" !h (String.length x)

let ser_funcs : (string, func) Hashtbl.t = Hashtbl.create 16
(* functions of {} -> X met while writing: the exports that call one and write X *)
let unit_applies : (string, Ty.t) Hashtbl.t = Hashtbl.create 4
(* and of Float -> X (a measure's function of a width, Host's Measure): the exports that call one with a number and write X *)
let float_applies : (string, Ty.t) Hashtbl.t = Hashtbl.create 4

let is_msg cx msg t = match msg with Some m -> Ty.show (norm cx t) = Ty.show (norm cx m) | None -> false

let rec ser_expr cx msg (t : Ty.t) (v : ex) : ex =
  if is_msg cx (Some msg) t then Call ("w_handle", [ v ])
  else match norm cx t with
  | Ty.Nat | Ty.Bool -> Call ("w_slot", [ f64_of_i32 v ])
  | Ty.Float -> Call ("w_slot", [ v ])
  | Ty.Text -> Call ("w_text", [ v ])
  | Ty.Record [] -> Drop v
  | Ty.Arrow (a, b) ->
    (match norm cx a with
     | Ty.Record [] -> ignore (ser_fn cx msg b); Hashtbl.replace unit_applies (type_key cx b) b
     | Ty.Float when not (is_msg cx (Some msg) b) -> ignore (ser_fn cx msg b); Hashtbl.replace float_applies (type_key cx b) b
     | _ -> ());
    Call ("w_handle", [ v ])
  | Ty.List _ | Ty.Record _ | Ty.Data _ as t -> Call (ser_fn cx msg t, [ v ])
  | t -> unsupported ("writing a value of type " ^ Ty.show t)

and ser_fn cx msg (t : Ty.t) : string =
  let t = norm cx t in
  let key = "ser_" ^ type_key cx t in
  if not (Hashtbl.mem ser_funcs key) then begin
    Hashtbl.replace ser_funcs key { name = key; params = []; results = []; body = Nop; export = false };
    let f =
      (match t with
       | Ty.List el ->
         let v = vt_of cx el in
         (* the count goes in a slot written first, filled in after *)
         let each = key ^ "_each" in
         Hashtbl.replace ser_funcs each
           { name = each; params = [ ("l", r_list); ("n", I32) ]; results = [ I32 ];
             body = If ([ I32 ], ref_is_null (Get "l"), Get "n",
                        Seq [ ser_expr cx msg el (unbox v (struct_get t_cell 0 (ref_as_non_null (Get "l"))));
                              RCall (each, [ struct_get t_cell 1 (ref_as_non_null (Get "l")); i32_add (Get "n") (I32c 1) ]) ]);
             export = false };
         { name = key; params = [ ("l", r_list) ]; results = [];
           body = Let ("at", I32, GGet "wp",
                       Seq [ Call ("w_slot", [ F64c 0. ]);
                             Store (0x39, 3, Get "at", f64_of_i32 (Call (each, [ Get "l"; I32c 0 ]))) ]);
           export = false }
       | Ty.Record fs ->
         let st = rec_struct cx fs in
         { name = key; params = [ ("r", Ref (false, st)) ]; results = [];
           body = Seq (List.mapi (fun k (_, a) -> ser_expr cx msg a (struct_get st k (Get "r"))) fs); export = false }
       | Ty.Data (Ty.HRef h, args) ->
         let _, cs = (match decl cx h with Some d -> d | None -> unsupported "writing an undeclared type") in
         let inst = (match Check.expose cx.cctx t with Ty.Variant v -> v | _ -> []) in
         let arms = List.mapi (fun k (l, fts) ->
             let ifs = (match List.assoc_opt l inst with Some p -> (match norm cx p with Ty.Record fs -> fs | _ -> []) | None -> []) in
             let pt = rec_type (List.mapi (fun j ft -> ("_" ^ string_of_int j, storage_vt cx ft)) fts) in
             let fields = List.mapi (fun j ft ->
                 let ity = (match List.assoc_opt ("_" ^ string_of_int j) ifs with Some t -> t | None -> Ty.Unknown) in
                 let raw = struct_get pt j (RefCast (false, pt, struct_get t_var 1 (Get "v"))) in
                 (* a type variable's field holds anyref: a message stays one (a handle); else unboxed *)
                 if is_msg cx (Some msg) ity then Call ("w_handle", [ raw ])
                 else ser_expr cx msg ity (match storage_vt cx ft with Any -> unbox (vt_of cx ity) raw | _ -> raw)) fts in
             (k, Seq fields)) cs in
         ignore args;
         { name = key; params = [ ("v", r_var) ]; results = [];
           body = Seq [ Call ("w_slot", [ f64_of_i32 (struct_get t_var 0 (Get "v")) ]);
                        List.fold_right (fun (k, body) acc -> If ([], i32_eq (struct_get t_var 0 (Get "v")) (I32c k), body, acc)) arms Nop ];
           export = false }
       | t -> unsupported ("writing a value of type " ^ Ty.show t)) in
    Hashtbl.replace ser_funcs key f
  end;
  key

(* the writer's runtime: a write pointer, room made by growing the memory, a table of handles *)
let writer : func list =
  let g n = Get n and i n = I32c n in
  let room n = When (i32_gt (i32_add (GGet "wp") n) (i32_mul (MemSize) (i 65536)),
                     Drop (MemGrow (i32_add (i32_div n (i 65536)) (i 1)))) in
  [ { name = "w_slot"; params = [ ("x", F64) ]; results = [];
      body = Seq [ room (i 8); Store (0x39, 3, GGet "wp", g "x"); GSet ("wp", i32_add (GGet "wp") (i 8)) ]; export = false };
    { name = "w_bytes"; params = [ ("t", r_text); ("k", I32); ("at", I32) ]; results = [];
      body = If ([], i32_ge (g "k") (array_len (g "t")), Nop,
                 Seq [ Store (0x3a, 0, i32_add (g "at") (g "k"), array_get_u t_text (g "t") (g "k"));
                       RCall ("w_bytes", [ g "t"; i32_add (g "k") (i 1); g "at" ]) ]); export = false };
    { name = "w_text"; params = [ ("t", r_text) ]; results = [];
      body = Let ("n", I32, array_len (g "t"),
             Seq [ Call ("w_slot", [ f64_of_i32 (g "n") ]); room (i32_add (g "n") (i 8));
                   Call ("w_bytes", [ g "t"; i 0; GGet "wp" ]);
                   GSet ("wp", i32_add (GGet "wp") (i32_and (i32_add (g "n") (i 7)) (i (-8)))) ]); export = false };
    { name = "w_handle"; params = [ ("v", Any) ]; results = [];
      body = Seq [ If ([], i32_lt (GGet "th") (TableSize 0), TableSet (0, GGet "th", g "v"), Drop (TableGrow (0, g "v", i 1)));
                   Call ("w_slot", [ f64_of_i32 (GGet "th") ]); GSet ("th", i32_add (GGet "th") (i 1)) ]; export = false };
    { name = "handle"; params = [ ("k", I32) ]; results = [ Any ]; body = TableGet (0, g "k"); export = true };
    (* text the host wrote at the start of memory, as a value *)
    { name = "w_read"; params = [ ("t", r_text); ("k", I32) ]; results = [];
      body = If ([], i32_ge (g "k") (array_len (g "t")), Nop,
                 Seq [ array_set t_text (g "t") (g "k") (Load (0x2d, 0, g "k"));
                       RCall ("w_read", [ g "t"; i32_add (g "k") (i 1) ]) ]); export = false } ]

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
  let funcs =
    let seen = Hashtbl.create 64 in
    List.filter (fun (f : func) -> if Hashtbl.mem seen f.name || Hashtbl.mem eq_funcs f.name then false else (Hashtbl.replace seen f.name (); true)) !funcs in
  (* a module (an app): each field exported under its own name, records as structs *)
  match shape cx h with
  | SModule fields ->
    let exports = List.filter_map (fun (l, sh) ->
        match sh with
        | SFun (ps, r) ->
          let pn = List.mapi (fun k p -> ("x" ^ string_of_int k, p)) ps in
          let args = List.concat_map (fun (n, p) ->
              match rec_fields cx p with
              | Some fs -> let st = rec_struct cx fs in List.mapi (fun k _ -> struct_get st k (Get n)) fs
              | None -> [ Get n ]) pn in
          let call = Call (fname h ^ "." ^ l, args) in
          let body, results =
            (match rec_fields cx r with
             | Some fs ->
               let ns = List.mapi (fun k (_, a) -> ("r" ^ string_of_int k, vt_of cx a)) fs in
               (LetM (ns, call, struct_new (rec_struct cx fs) (List.map (fun (n, _) -> Get n) ns)), [ Ref (false, rec_struct cx fs) ])
             | None -> (call, [ vt_of cx r ])) in
          Some { name = l; params = List.map (fun (n, p) -> (n, vt_of cx p)) pn; results; body; export = true }
        | SConst ty -> Some { name = l; params = []; results = [ vt_of cx ty ]; body = Call (gname h ^ "." ^ l, []); export = true }
        | _ -> None) fields in
    (* an app (init, update, view, subs): the model kept in the module, the view and the
       subscriptions written to memory for the host *)
    let app =
      (match List.assoc_opt "init" fields, List.assoc_opt "update" fields, List.assoc_opt "view" fields with
       | Some (SConst model_ty), Some (SFun ([ msg_ty; _ ], _)), Some (SFun (_, view_ty)) ->
         Hashtbl.reset ser_funcs; Hashtbl.reset unit_applies; Hashtbl.reset float_applies;
         let mst = vt_of cx model_ty in
         let model = (match mst with Ref (_, t) -> ref_as_non_null (RefCast (true, t, GGet "model")) | _ -> unsupported "a model that is not a record") in
         let write t v = Seq [ GSet ("wp", I32c 0); GSet ("th", I32c 0); ser_expr cx msg_ty t v; GGet "wp" ] in
         let subs = (match List.assoc_opt "subs" fields with
             | Some (SFun (_, subs_ty)) -> [ { name = "app_subs"; params = []; results = [ I32 ]; body = write subs_ty (Call ("subs", [ model ])); export = true } ]
             | _ -> []) in
         let view = { name = "app_view"; params = []; results = [ I32 ]; body = write view_ty (Call ("view", [ model ])); export = true } in
         let closure_call arg = CallRef (t_fty, [ struct_get t_clo 1 (RefCast (false, t_clo, Get "f")); arg; struct_get t_clo 0 (RefCast (false, t_clo, Get "f")) ]) in
         let applies = List.map (fun (key, x) ->
             { name = "app_apply_unit_" ^ key; params = [ ("f", Any) ]; results = [ I32 ];
               body = write x (unbox (vt_of cx x) (closure_call (struct_new t_unit []))); export = true })
             (List.of_seq (Hashtbl.to_seq unit_applies))
           @ List.map (fun (key, x) ->
             { name = "app_apply_flt_" ^ key; params = [ ("f", Any); ("x", F64) ]; results = [ I32 ];
               body = write x (unbox (vt_of cx x) (closure_call (box F64 (Get "x")))); export = true })
             (List.of_seq (Hashtbl.to_seq float_applies)) in
         [ { name = "app_init"; params = []; results = []; body = GSet ("model", Call ("init", [])); export = true };
           { name = "app_update"; params = [ ("m", Any) ]; results = [];
             body = GSet ("model", Call ("update", [ unbox (vt_of cx msg_ty) (Get "m"); model ])); export = true };
           view;
           (* a function of Text or Float to a message, called by the host (keys, frames) with what it wrote or a number *)
           { name = "app_apply_text"; params = [ ("f", Any); ("n", I32) ]; results = [ Any ];
             body = Let ("t", r_text, array_new_default t_text (Get "n"), Seq [ Call ("w_read", [ Get "t"; I32c 0 ]); closure_call (Get "t") ]);
             export = true };
           { name = "app_apply_float"; params = [ ("f", Any); ("x", F64) ]; results = [ Any ]; body = closure_call (box F64 (Get "x")); export = true } ]
         @ subs @ applies @ writer @ List.of_seq (Hashtbl.to_seq_values ser_funcs)
       | _ -> []) in
    let app_globals = if app = [] then [] else
        [ { gname = "wp"; gty = I32; ginit = I32c 0 }; { gname = "th"; gty = I32; ginit = I32c 0 }; { gname = "model"; gty = Any; ginit = RefNull t_unit } ] in
    emit_module ~globals:({ gname = "stamps"; gty = I32; ginit = I32c 0 } :: app_globals @ !globals) ?memory:(if app = [] then None else Some 16) ~tables:(if app = [] then 0 else 1)
      (all_types ()) (List.map loop_self (rt @ funcs @ List.of_seq (Hashtbl.to_seq_values eq_funcs) @ exports @ app))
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
  emit_module ~globals:({ gname = "stamps"; gty = I32; ginit = I32c 0 } :: !globals) (all_types ()) (List.map loop_self (rt @ funcs @ List.of_seq (Hashtbl.to_seq_values eq_funcs)))
