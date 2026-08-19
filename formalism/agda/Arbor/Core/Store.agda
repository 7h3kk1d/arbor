{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Part II — the term store (arbor-core §sec:store)
--
-- Now an INSTANTIATION. The store, ingest, reconstruction, references and
-- well-formedness are proved once in Arbor.Generic.Store, over any signature;
-- this module supplies the core signature and specializes the two definitions
-- that mention closedness, which the signature deliberately does not model.
--
-- What that buys: arbor-stlc's two-sorted entry is a second instantiation
-- rather than a second copy. What it costs: nothing at the level of the paper —
-- def:core's four constructors survive as pattern synonyms, so proofs still
-- read and case-split as four cases.
------------------------------------------------------------------------

open import Arbor.Core.Params using (Params)

module Arbor.Core.Store (P : Params) where

open Params P public

open import Arbor.Core.Node public using
  (coreSig; node; nvar; nlam; napp; nref; CoreShape; cvar; clam; capp; cref)
-- Hash, hash and (★) come through from the generic store, which re-exports
-- them from the model.
open import Arbor.Generic.Store coreSig hashModel public
  hiding (ClosedIn; WF; ClosedIn-mono)
import Arbor.Generic.Store coreSig hashModel as G

open import Arbor.Core.Syntax Hash public using
  ( var; lam; app; ref
  ; _⊢_; s-var; s-lam; s-app; s-ref; Closed
  ; ↑; ↓; [_↦_]_; beta
  ; ⊢-mono; ↑-preserves; ↑¹-scoped; subst-scoped
  ; NotFree; nf-var; nf-lam; nf-app; nf-ref
  ; scoped-notfree; subst-notfree; ↓-scoped; beta-closed
  ; substRefsD-scoped
  ; refsT-lam; refsT-app; ∈-lam; ∈-lam⁻; ∈-app; ∈-app⁻
  ; ↑-refs; ↓-refs; subst-refs; beta-refs )

open import Data.Product using (_×_; _,_; ∃; ∃-syntax; proj₁; proj₂)
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)

------------------------------------------------------------------------
-- Reconstruction's four cases (def:ingest), as pattern synonyms over the one
-- generic constructor. r-var and r-ref both have zero structural children, so
-- the shape has to be named to tell them apart.

-- The reference vector has to be pinned as well as the shape, or the
-- reconstructed term is ⟨ cvar i , ⟦⟧ , rs ⟩ with rs free rather than `var i`.
pattern r-var {i} e         = rec {s = cvar i} {rs = ⟦⟧} e []
pattern r-lam {c} e d       = rec {s = clam} {ss = c ◂ ⟦⟧} {rs = ⟦⟧} e (d ∷ [])
pattern r-app {c₁} {c₂} e d₁ d₂ =
  rec {s = capp} {ss = c₁ ◂ c₂ ◂ ⟦⟧} {rs = ⟦⟧} e (d₁ ∷ d₂ ∷ [])
pattern r-ref {r} e         = rec {s = cref} {rs = r ◂ ⟦⟧} e []

------------------------------------------------------------------------
-- The two definitions that mention binding (def:wf clause (ii))

ClosedIn : Store → Hash → Set
ClosedIn = G.ClosedIn Closed

WF : Store → Set
WF = G.WF Closed

module WF = G.WF

ClosedIn-mono : ∀ {σ σ′ h} → σ ⊑ σ′ → ClosedIn σ h → ClosedIn σ′ h
ClosedIn-mono = G.ClosedIn-mono
