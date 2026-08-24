{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- M3, in progress — constructing the migration rewrite ρ (arbor-core
-- def:cascade)
--
-- What lands here: finiteness as a separate assumption, and ρ itself, defined
-- by well-founded recursion exactly as def:cascade prescribes. What does NOT
-- land here yet: the registration of ρ's image into Σ′, and the proof that Σ′
-- is well-formed. See the header note at the bottom and ../open-questions.md.
------------------------------------------------------------------------

open import Arbor.Core.Params using (Params)

module Arbor.Core.Rewrite (P : Params) where

open import Arbor.Core.Preservation P public

open import Arbor.Hash using (HashModel)
open HashModel hashModel using (_≟_)

open import Data.Bool.Base using (Bool; true; false)
open import Data.List.Base using (List; []; _∷_)
open import Data.List.Membership.Propositional using (_∈_)
open import Data.List.Relation.Unary.Any using (here; there)
open import Data.Maybe.Base using (Maybe; just; nothing)
open import Data.Product using (Σ; _×_; _,_; ∃; ∃-syntax; proj₁; proj₂)
open import Data.Sum.Base using (_⊎_; inj₁; inj₂)
open import Relation.Binary.PropositionalEquality using (_≡_; refl; sym; trans; cong; subst)
open import Arbor.Prelude using (nothing≢just)
open import Data.Empty using (⊥-elim)
open import Relation.Nullary using (¬_)
open import Relation.Nullary.Decidable.Core using (Dec; yes; no)

------------------------------------------------------------------------
-- Finiteness, as a separate assumption
--
-- The paper says Σ is a *finite* partial function, but only migration and the
-- decidability results use that. Rather than change def:store — which would
-- ripple through every proof in the development — finiteness is a predicate
-- assumed exactly where it is needed.

record Finite (σ : Store) : Set where
  field
    support  : List Hash
    complete : ∀ {h} → h ∈dom σ → h ∈ support

------------------------------------------------------------------------
-- The rewrite (def:cascade), CONSTRUCTED
--
-- Under reference transparency ρ is an ORDINARY STRUCTURAL RECURSION on the
-- reconstructed term. The opaque construction needed well-founded recursion on
-- wf clause (iii) plus rho-irr — a double induction proving ρ's value does not
-- depend on which accessibility proof it was handed, since Acc is propositional
-- only up to funext and --safe does not provide it. All of that is gone, along
-- with the acyclicity transfer and the ρ̂-closure argument that discharged wf
-- clauses (ii)-(iii) for the migrated store.
--
-- Where SCOPE went: def:cascade guards ρ̂ by the strategy's scope, "structure
-- always propagates, reference edges only into scope". With no reference edges
-- that guard has no site, so the store-level rewrite is unconditionally Follow
-- and pin/explicit must act on the NAMESPACE — which names get rebound to
-- ρ-images. See formalism/open-questions.md.

module Rho (σ : Store) (wf : WF σ) (gold : Hash) (tnew : Term) where

  gnew : Hash
  gnew = hashOf tnew

  reconDec : (h : Hash) → Dec (Recon σ h)
  reconDec h with σ h in look
  ... | just n  = yes (WF.recon-total wf (n , look))
  ... | nothing = no λ R → ⊥-elim (nothing≢just
                    (trans (sym look) (proj₂ (⇝-∈dom (proj₂ R)))))

  rw    : Term → Term
  rwDec : (t : Term) → Dec (hashOf t ≡ gold) → Term
  rw t = rwDec t (hashOf t ≟ gold)
  rwDec t         (yes _) = tnew
  rwDec (var i)   (no _)  = var i
  rwDec (lam t)   (no _)  = lam (rw t)
  rwDec (app t u) (no _)  = app (rw t) (rw u)

  ρDec : (h : Hash) → Dec (Recon σ h) → Hash
  ρDec h (yes R) = hashOf (rw (proj₁ R))
  ρDec h (no _)  = h

  ρ : Hash → Hash
  ρ h = ρDec h (reconDec h)

  -- THE defining equation, with no accessibility proof in sight.
  ρ-at : ∀ {h t} → σ ⊢ h ⇝ t → ρ h ≡ hashOf (rw t)
  ρ-at {h} {t} d with reconDec h
  ... | yes (t′ , d′) = cong (λ u → hashOf (rw u)) (⇝-func d′ d)
  ... | no ¬R         = ⊥-elim (¬R (t , d))

  ρ-seed : HashKeyed σ → gold ∈dom σ → ρ gold ≡ gnew
  ρ-seed kd mem with WF.recon-total wf mem
  ... | (t , d) = trans (ρ-at d) (cong hashOf (step (hashOf t ≟ gold)))
    where
    step : (dec : Dec (hashOf t ≡ gold)) → rwDec t dec ≡ tnew
    step (yes _) = refl
    step (no ¬p) = ⊥-elim (¬p (⇝-hashOf kd d))

  ------------------------------------------------------------------------
  -- Registering the image. Ingest is hash-consing, so the fold may visit
  -- `support` in ANY order — and under transparency that is not even a finding,
  -- since no step has a premise about another entry's image.

  rewritten : (h : Hash) → Recon σ h → Term
  rewritten h (t , d) = rw t

  registerOne : Store → Hash → Store
  registerOne s h with reconDec h
  ... | yes R = proj₁ (ingest s (rewritten h R))
  ... | no  _ = s

  registerAll : Store → List Hash → Store
  registerAll s []       = s
  registerAll s (h ∷ hs) = registerAll (registerOne s h) hs

  registerOne-keyed : ∀ s h → HashKeyed s → HashKeyed (registerOne s h)
  registerOne-keyed s h kd with reconDec h
  ... | yes R = ingest-keyed (rewritten h R) s kd
  ... | no  _ = kd

  registerOne-⊑ : ∀ s h → HashKeyed s → s ⊑ registerOne s h
  registerOne-⊑ s h kd with reconDec h
  ... | yes R = ingest-⊑ (rewritten h R) s kd
  ... | no  _ = ⊑-refl

  registerAll-keyed : ∀ s hs → HashKeyed s → HashKeyed (registerAll s hs)
  registerAll-keyed s []       kd = kd
  registerAll-keyed s (h ∷ hs) kd =
    registerAll-keyed (registerOne s h) hs (registerOne-keyed s h kd)

  registerAll-⊑ : ∀ s hs → HashKeyed s → s ⊑ registerAll s hs
  registerAll-⊑ s []       kd = ⊑-refl
  registerAll-⊑ s (h ∷ hs) kd =
    ⊑-trans (registerOne-⊑ s h kd)
            (registerAll-⊑ (registerOne s h) hs (registerOne-keyed s h kd))

  registerOne-recon : ∀ s h → HashKeyed s → (∀ {g} → g ∈dom s → Recon s g) →
                      ∀ {g} → g ∈dom (registerOne s h) → Recon (registerOne s h) g
  registerOne-recon s h kd recT with reconDec h
  ... | yes R = ingest-recon (rewritten h R) s kd recT
  ... | no  _ = recT

  registerAll-recon : ∀ s hs → HashKeyed s → (∀ {g} → g ∈dom s → Recon s g) →
                      ∀ {g} → g ∈dom (registerAll s hs) → Recon (registerAll s hs) g
  registerAll-recon s []       kd recT = recT
  registerAll-recon s (h ∷ hs) kd recT =
    registerAll-recon (registerOne s h) hs
      (registerOne-keyed s h kd) (registerOne-recon s h kd recT)

  module _ (fin : Finite σ) where
    open Finite fin

    Σ′ : Store
    Σ′ = registerAll σ support

    Σ′-grows : HashKeyed σ → σ ⊑ Σ′
    Σ′-grows kd = registerAll-⊑ σ support kd

    Σ′-keyed : HashKeyed σ → HashKeyed Σ′
    Σ′-keyed kd = registerAll-keyed σ support kd

    Σ′-wf : HashKeyed σ → WF Σ′
    Σ′-wf kd = record
      { recon-total = registerAll-recon σ support kd (WF.recon-total wf) }

    -- thm:migosc clause (c): a value, not a promise.
    rewriteData : HashKeyed σ → gold ∈dom σ → RewriteData σ gold gnew
    rewriteData kd mem = record
      { ρ     = ρ
      ; σ′    = Σ′
      ; grows = Σ′-grows kd
      ; keyed = Σ′-keyed
      ; seed  = ρ-seed kd mem
      ; wf′   = λ _ kd′ → Σ′-wf kd′
      }

------------------------------------------------------------------------
-- M3 under transparency — what was built and what it cost
--
-- The migration rewrite of def:cascade, constructed, with all of def:wf's
-- surviving content re-established for the migrated store. Compared with the
-- opaque construction (545 lines) this is a third of the size, and the two
-- findings that construction turned on are both dissolved rather than reused:
--
-- 1. "The fold needs no dependency order" was a real finding under opacity,
--    and it needed ingest-tgt-big — a lemma whose conclusion is pinned to the
--    final store — to be expressible at all. Here no fold step has a premise
--    about another entry's image, so there is nothing to order.
--
-- 2. "ρ's non-injectivity is not the obstacle it looked like" was about
--    transferring ACYCLICITY along ρ. There is no acyclicity clause left, so
--    the question does not arise. ρ is still non-injective — that is
--    content-addressing working as intended — and now nothing needs it not
--    to be.
--
-- Finiteness is still the one thing assumed rather than derived, and still only
-- registration uses it.
