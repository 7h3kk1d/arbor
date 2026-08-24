{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Terms and nodes over any signature (arbor-core def:node, def:core)
--
-- Under reference transparency a deep term mentions no hashes at all: it is a
-- finite tree over Shape. That is why this module takes no Hash parameter and
-- Term is declared at top level, where the opaque version had to nest it
-- inside `module WithHash (Hash : Set)` to give reference children somewhere
-- to live.
--
-- Gone with the reference shape: refsT, refsV, substRefsD, mapIn, and their
-- congruence and provenance lemmas. Migration substitutes at the SHALLOW
-- level (Arbor.Generic.Rewrite) and needs none of that plumbing, because a
-- term has no reference leaves to thread membership proofs through.
------------------------------------------------------------------------

open import Arbor.Sig using (Sig)

module Arbor.Generic.Syntax (Σg : Sig) where

open Sig Σg public using (Shape; arity)

open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)
open import Relation.Binary.PropositionalEquality using (_≡_; refl)

------------------------------------------------------------------------
-- The shallow node (def:node): every child is a hash.

record Node (H : Set) : Set where
  constructor node
  field
    shape : Shape
    chil  : Vec H (arity shape)

-- Projections out of a node equality. Needed because a node's child vector
-- has a type depending on its shape, so the shape has to be equated first
-- before Agda can even state that the vectors are.
node-shape : ∀ {H} {n m : Node H} → n ≡ m → Node.shape n ≡ Node.shape m
node-shape refl = refl

node-chil : ∀ {H s} {cs cs′ : Vec H (arity s)} →
            node s cs ≡ node s cs′ → cs ≡ cs′
node-chil refl = refl

------------------------------------------------------------------------
-- Deep terms (def:core): a finite tree, no hashes.

data Term : Set where
  ⟨_,_⟩ : (s : Shape) → Vec Term (arity s) → Term
