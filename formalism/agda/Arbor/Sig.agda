{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- The syntax signature
--
-- What the store layer needs to know about a language, and no more: a set of
-- node shapes, and for each shape how many children it has.
--
-- ONE arity, not two. Under reference transparency (docs/design/decisions.md
-- 2026-08-24) there is no reference *shape*, so there are no reference
-- children, so the shallow/deep split stops being a split in the signature: a
-- stored node has all its children as hashes, and a deep term has all of them
-- recursive. The split is now entirely in what fills the vector.
--
-- This retracts the 2026-08-19 finding recorded in 3126f36 ("TWO arities per
-- shape — that is what the store's shallow/deep split forces"). It forced two
-- arities only because a reference was a node, and it no longer is.
--
-- Arities rather than position TYPES, deliberately, and this part stands. With
-- `Pos s → Term` the functionality of reconstruction would need function
-- extensionality to equate two children-functions, and --safe does not provide
-- it. `Vec Term (arity s)` keeps equality structural.
--
-- What the signature does NOT model is binding. Scoping, shift, substitution
-- and β are language-layer and stay concrete.
------------------------------------------------------------------------

module Arbor.Sig where

open import Data.Nat.Base using (ℕ)

record Sig : Set₁ where
  field
    Shape : Set
    arity : Shape → ℕ
