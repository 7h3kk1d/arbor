/* A parameterized type synonym, as a content-addressed definition.

   `Ui[m] = mu w. UiF[m, w]` is stored as `{arity: 1, body: <hash>}`, where the
   body is an ordinary type whose free `TVar`s ARE its parameters: the parameter at
   declaration position p is `TVar(arity - 1 - p)`, so a parameter list reads like a
   telescope of binders with the last one innermost, exactly as nested `Forall`s do.
   Expansion is `Typecheck.retarget` — the same parallel telescope substitution
   ascription and open already use.

   **What is and is not being addressed here.** Hashing the type *function* would
   mean hashing a type-level lambda, which needs kinds and type-level beta — F-omega,
   the thing a synonym exists to avoid. What is hashed instead is the
   *abbreviation*: an arity and a body with free variables, both of which the type
   language already has. Expansion still happens at resolution and nothing ever
   acquires kind `* -> *`; a synonym is simply no longer allowed to be less of a
   definition than the types it abbreviates.

   Consequences, all of them the point:
   - it has a hash, so it binds in the namespace like anything else — several names
     for one synonym, renaming by rebinding, and no name in stored bytes;
   - the notation memo keys by that hash rather than by a name, so it cannot go
     stale (a different body is a different hash; a rename changes only what prints);
   - parameter names are dropped like every other binder name, so `type Ui[m]` and
     `type Ui[model]` are the same definition;
   - and a synonym is still NOT a type: nothing of kind `*` is stored here, so a
     name bound to one cannot be used bare in type position. */

type t = {
  arity: int,
  body: Hash.t,
};

let create = (~arity: int, body: Hash.t): t => {arity, body};

/* Sort byte 'S' keeps synonym hashes disjoint from terms ('P'), types ('T') and
   labels ('L'). Arity is one byte: 255 parameters is not a limit anyone will meet,
   and the encoding stays self-delimiting. */
let encode = (s: t): string => {
  let b = Buffer.create(48);
  Buffer.add_char(b, 'S');
  Buffer.add_uint8(b, s.arity);
  Buffer.add_string(b, s.body);
  Buffer.contents(b);
};
