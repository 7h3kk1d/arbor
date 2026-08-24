{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- The STLC rung as a signature (arbor-stlc def:entry)
--
-- Nine shapes: seven term entries and two type entries. Both sorts live in one
-- Shape set over one hash space, which is the paper's own position — def:entry
-- has a single injective ⌈·⌉ over the whole sum and derives the sorts'
-- disjointness as "a corollary, not an axiom".
--
-- Sort discipline is therefore a PREDICATE here (Arbor.Stlc.Syntax), not an
-- index. def:reconstruct instead folds it into definedness, by giving
-- `reconstruct` and `reconstructTy` separate partial functions; one relation
-- plus a well-sortedness predicate says the same thing. Recorded as a
-- presentational divergence in ../../open-questions.md.
--
-- EIGHT shapes, not nine. Under reference transparency (docs/design/decisions.md
-- 2026-08-24) `sref` is gone: naming a term by reference does not change its
-- hash, so a reference is not a node. The observation it used to illustrate —
-- that type entries are isolated vertices of the reference graph — is now
-- trivially true of every entry, since there is no reference graph. What
-- replaces it is containment, and there `nlamT`'s annotation is an ordinary
-- child like any other.
------------------------------------------------------------------------

module Arbor.Stlc.Node where

open import Arbor.Sig using (Sig)
import Arbor.Generic.Syntax as GS

open import Data.Nat.Base using (ℕ)
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)

data StlcShape : Set where
  -- term entries (def:entry, first line)
  svar   : ℕ → StlcShape   -- Var i
  slamT  : StlcShape       -- LamT T t   : annotation + body
  sapp   : StlcShape       -- App t u
  strue  : StlcShape       -- true
  sfalse : StlcShape       -- false
  sif    : StlcShape       -- If c a b
  -- type entries (def:entry, second line)
  sTBool : StlcShape       -- Bool
  sTArr  : StlcShape       -- T ⇒ U

stlcSig : Sig
stlcSig = record
  { Shape = StlcShape
  ; arity = λ { (svar _) → 0 ; slamT → 2 ; sapp → 2 ; strue → 0 ; sfalse → 0
              ; sif → 3 ; sTBool → 0 ; sTArr → 2 }
  }

Node : Set → Set
Node = GS.Node stlcSig

open GS stlcSig public using (node)

pattern nvar i      = node (svar i) ⟦⟧
pattern nlamT hT h  = node slamT (hT ◂ h ◂ ⟦⟧)
pattern napp h₁ h₂  = node sapp (h₁ ◂ h₂ ◂ ⟦⟧)
pattern ntrue       = node strue ⟦⟧
pattern nfalse      = node sfalse ⟦⟧
pattern nif c a b   = node sif (c ◂ a ◂ b ◂ ⟦⟧)
pattern nTBool      = node sTBool ⟦⟧
pattern nTArr A B   = node sTArr (A ◂ B ◂ ⟦⟧)
