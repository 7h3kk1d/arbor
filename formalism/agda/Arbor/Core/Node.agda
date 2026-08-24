{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Shallow nodes — arbor-core (def:node) — and the graph-layer instance
--
-- "A node is one constructor deep, with hash-typed children." The entry type
-- is parameterized over the hash type so that Arbor.Hash's HashModel record
-- can mention it without circularity.
--
-- THREE constructors, not four. Under reference transparency
-- (docs/design/decisions.md 2026-08-24) naming a term by reference does not
-- change its hash, so a reference cannot be a node: ⌈nref h⌉ = h would collide
-- with whatever node already sits at h, and Σ is a partial FUNCTION. The node
-- set is therefore p4's own, which is where def:node started before the
-- 2026-07-23 decision added nref (formalism/decisions.md 2026-08-24 retracts
-- that entry's rationale).
------------------------------------------------------------------------

module Arbor.Core.Node where

open import Data.List.Base using (List; []; _∷_; map)
open import Data.Nat.Base using (ℕ)
open import Data.Product using (_×_; _,_)
open import Function.Base using (id)
open import Relation.Binary.PropositionalEquality using (_≡_; refl)

data Node (H : Set) : Set where
  nvar : ℕ → Node H
  nlam : H → Node H
  napp : H → H → Node H

------------------------------------------------------------------------
-- Constructor injectivity
--
-- Free in Agda, but named because the (⇒) half of thm:alpha is exactly
-- "equal root hashes force equal top nodes (★), hence equal child hashes",
-- and these are the "hence".

nvar-inj : ∀ {H} {i j : ℕ} → nvar {H} i ≡ nvar j → i ≡ j
nvar-inj refl = refl

nlam-inj : ∀ {H} {a b : H} → nlam a ≡ nlam b → a ≡ b
nlam-inj refl = refl

napp-inj : ∀ {H} {a b c d : H} → napp a b ≡ napp c d → (a ≡ c) × (b ≡ d)
napp-inj refl = refl , refl


------------------------------------------------------------------------
-- A node's own child hashes
--
-- Under reference transparency this IS def:refs: containment is the only edge
-- relation, since there is no sparser "cites" to distinguish from it. The
-- opaque version had `children` and `refsOf` side by side, plus mapE carrying
-- one function for each; ρ# collapses to mapping this one list.

children : ∀ {H} → Node H → List H
children (nvar _)     = []
children (nlam c)     = c ∷ []
children (napp c₁ c₂) = c₁ ∷ c₂ ∷ []
