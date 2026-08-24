{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Ingest preserves well-formedness, over any signature
--
-- Under reference transparency def:wf has one clause, so this file is the
-- ingest-recon induction and nothing else.
--
-- What left with clauses (ii) and (iii), and why none of it is missed:
--
--   * ingest-tgt-big and the whole WithClosed submodule served clause (ii),
--     "reference targets denote closed terms". No reference leaves, no clause.
--     Its obligation moves to Bind (Arbor.Core.Config), where naming a closed
--     stored term is what confers definition-hood.
--   * ingest-edges and ingest-prov served clause (iii), acyclicity of the
--     reference graph, which existed to give ρ a well-founded order. ρ now
--     recurses on the reconstruction derivation that clause (i) supplies.
--
-- So the 2026-08-19 finding that the generic form is shorter than the concrete
-- one still holds, and transparency compounds it: 204 lines to ~55.
------------------------------------------------------------------------

open import Arbor.Sig using (Sig)
open import Arbor.Hash using (HashModel)
import Arbor.Generic.Syntax as GS

module Arbor.Generic.Preservation
  (Σg : Sig) (HM : HashModel (GS.Node Σg)) where

open import Arbor.Generic.Store Σg HM public

open import Data.Product using (_,_; proj₁; proj₂)
open import Data.Sum.Base using (inj₁; inj₂)
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)
open import Relation.Binary.PropositionalEquality using (_≡_; refl; sym; subst)

------------------------------------------------------------------------
-- Growth past the root registration, named once

grow-root : ∀ s (ts : Vec Term (arity s)) σ → HashKeyed σ →
            proj₁ (ingestV σ ts) ⊑ proj₁ (ingest σ ⟨ s , ts ⟩)
grow-root s ts σ kd = ⊑-update (keyed-undisturbed (ingestV-keyed ts σ kd) _)

------------------------------------------------------------------------
-- wf (i): every stored hash reconstructs

mutual
  ingest-recon : ∀ t σ → HashKeyed σ →
                 (∀ {h} → h ∈dom σ → Recon σ h) →
                 ∀ {h} → h ∈dom (proj₁ (ingest σ t)) →
                 Recon (proj₁ (ingest σ t)) h
  ingest-recon t@(⟨ s , ts ⟩) σ kd recT mem
    with update-dom (node s (proj₂ (ingestV σ ts))) mem
  ... | inj₁ eq = subst (Recon _) (sym eq) (t , ingest-⇝ t σ kd)
  ... | inj₂ m₁ with ingestV-recon ts σ kd recT m₁
  ...   | (t′ , d) = t′ , ⇝-mono (grow-root s ts σ kd) d

  ingestV-recon : ∀ {n} (ts : Vec Term n) σ → HashKeyed σ →
                  (∀ {h} → h ∈dom σ → Recon σ h) →
                  ∀ {h} → h ∈dom (proj₁ (ingestV σ ts)) →
                  Recon (proj₁ (ingestV σ ts)) h
  ingestV-recon ⟦⟧       σ kd recT mem = recT mem
  ingestV-recon (t ◂ ts) σ kd recT mem =
    ingestV-recon ts (proj₁ (ingest σ t)) (ingest-keyed t σ kd)
                  (ingest-recon t σ kd recT) mem

------------------------------------------------------------------------
-- thm:wf, generically

ingest-wf : ∀ t σ → HashKeyed σ → WF σ → WF (proj₁ (ingest σ t))
ingest-wf t σ kd w = record
  { recon-total = ingest-recon t σ kd (WF.recon-total w) }
