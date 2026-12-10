{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- The untyped λ-calculus as a signature (arbor-core def:node, def:core)
--
-- Four shapes, with their structural and reference arities. This is the whole
-- of what the store layer needs to know about the language; everything else
-- about it — binders, scoping, β — lives in Arbor.Core.Syntax, which the
-- signature deliberately does not model.
--
-- def:core's four constructors are recovered exactly, as pattern synonyms over
-- the generic term (see Arbor.Core.Syntax). So the correspondence between paper
-- and mechanization is unchanged: `lam t` is still `lam t`.
------------------------------------------------------------------------

module Arbor.Core.Node where

open import Arbor.Sig using (Sig)
import Arbor.Generic.Syntax as GS

open import Data.Nat.Base using (ℕ)

data CoreShape : Set where
  cvar : ℕ → CoreShape   -- Var i     : 0 structural, 0 reference
  clam : CoreShape       -- Lam t     : 1 structural, 0 reference
  capp : CoreShape       -- App t u   : 2 structural, 0 reference
  cref : CoreShape       -- Ref h     : 0 structural, 1 reference

coreSig : Sig
coreSig = record
  { Shape  = CoreShape
  ; sArity = λ { (cvar _) → 0 ; clam → 1 ; capp → 2 ; cref → 0 }
  ; rArity = λ { (cvar _) → 0 ; clam → 0 ; capp → 0 ; cref → 1 }
  }

-- The shallow node (def:node), at this signature.
Node : Set → Set
Node = GS.Node coreSig

open GS coreSig public using (node)

-- And its four constructors, recovered. As with the term's, these are pattern
-- synonyms, so they serve in patterns and expressions alike.
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)

pattern nvar i     = node (cvar i) ⟦⟧ ⟦⟧
pattern nlam c     = node clam (c ◂ ⟦⟧) ⟦⟧
pattern napp c₁ c₂ = node capp (c₁ ◂ c₂ ◂ ⟦⟧) ⟦⟧
pattern nref r     = node cref ⟦⟧ (r ◂ ⟦⟧)
