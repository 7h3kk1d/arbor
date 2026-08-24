{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- The migration rewrite, over any signature (arbor-core def:cascade)
--
-- Under reference transparency ρ is an ORDINARY STRUCTURAL RECURSION.
--
-- The opaque version defined ρ by well-founded recursion on wf clause (iii),
-- because a reference edge left the term and had to be followed through the
-- store. It then needed rho-irr — a double induction showing ρ's value does not
-- depend on WHICH accessibility proof was handed to it — because Acc is
-- propositional only up to funext, which --safe does not provide. All of that
-- is gone. A deep term is a finite tree with no indirection, so there is
-- nothing left to be well-founded about, and thm:migosc clause (c) comes from a
-- function defined by pattern matching.
--
-- WHERE SCOPE WENT, and this is a real consequence rather than a tidy-up.
-- def:cascade guards ρ̂ by the strategy's scope: "structural edges always
-- propagate, reference edges only into scope". With no reference edges that
-- guard has no site, so the store-level rewrite is unconditionally Follow.
-- pin/follow/explicit survive as def:strategy but must act on the NAMESPACE —
-- which names get rebound to ρ-images — not on the traversal. That agrees with
-- 04-naming-layer.md ("upgrading callers is the editing layer's job, not the
-- substrate's"); it is recorded in formalism/open-questions.md as the one place
-- transparency moves a decision rather than deleting one.
------------------------------------------------------------------------

open import Arbor.Sig using (Sig)
open import Arbor.Hash using (HashModel)
import Arbor.Generic.Syntax as GS

module Arbor.Generic.Rewrite
  (Σg : Sig) (HM : HashModel (GS.Node Σg)) where

open import Arbor.Generic.Preservation Σg HM public

open HashModel HM using (_≟_)

open import Data.Bool.Base using (Bool; true; false)
open import Data.Empty using (⊥-elim)
open import Data.List.Base using (List; []; _∷_)
open import Data.List.Membership.Propositional using (_∈_)
open import Data.List.Relation.Unary.Any using (here; there)
open import Data.Maybe.Base using (Maybe; just; nothing)
open import Data.Product using (_×_; _,_; ∃; proj₁; proj₂)
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)
open import Relation.Binary.PropositionalEquality
  using (_≡_; refl; sym; trans; cong; subst)
open import Relation.Nullary.Decidable.Core using (Dec; yes; no)
open import Arbor.Prelude using (nothing≢just)

------------------------------------------------------------------------
-- Scope (def:strategy). Retained because the paper defines it, and because it
-- is still what an editing layer chooses; NOT consulted below — see the header.

Scope : Set
Scope = Hash → Bool

pin : Scope
pin _ = false

follow : Scope
follow _ = true

explicit : (Hash → Bool) → Scope
explicit S = S

------------------------------------------------------------------------
-- What a migration rewrite must deliver (def:cascade + def:migrate's store
-- half). Constructed at the end of this module.

record RewriteData (σ : Store) (gold gnew : Hash) : Set where
  field
    ρ     : Hash → Hash
    σ′    : Store
    grows : σ ⊑ σ′
    keyed : HashKeyed σ → HashKeyed σ′
    seed  : ρ gold ≡ gnew
    wf′   : WF σ → HashKeyed σ → WF σ′

record Finite (σ : Store) : Set where
  field
    support  : List Hash
    complete : ∀ {h} → h ∈dom σ → h ∈ support

------------------------------------------------------------------------
-- The rewrite
--
--   ρ(h) = ⌈ rw(reconstruct(Σ,h)) ⌉     for h ∈ dom(Σ)
--   ρ(h) = h                            otherwise
--
-- where rw replaces any subterm hashing to g_old by the new content, and
-- otherwise descends. The seed is given as a TERM rather than a hash, because
-- replacing a subterm needs the replacement's content — the opaque version
-- could exchange one reference leaf for another without ever leaving the term.

module Rho (σ : Store) (wf : WF σ) (gold : Hash) (tnew : Term) where

  gnew : Hash
  gnew = hashOf tnew

  -- Whether h is stored, as a DECISION. ρ branches on this, so a proof about ρ
  -- can `with` on it; branching on `σ h` while carrying a proof that it is
  -- `σ h` cannot, since with-abstraction would have to abstract a term whose
  -- type mentions the term being abstracted.
  reconDec : (h : Hash) → Dec (Recon σ h)
  reconDec h with σ h in look
  ... | just n  = yes (WF.recon-total wf (n , look))
  ... | nothing = no λ R → ⊥-elim (nothing≢just
                    (trans (sym look) (proj₂ (⇝-∈dom (proj₂ R)))))

  ------------------------------------------------------------------------
  -- rw: structural recursion on the term. No Acc, no irrelevance lemma.

  mutual
    rw : Term → Term
    rw t = rwDec t (hashOf t ≟ gold)

    rwDec : (t : Term) → Dec (hashOf t ≡ gold) → Term
    rwDec t          (yes _) = tnew
    rwDec ⟨ s , ts ⟩ (no _)  = ⟨ s , rwV ts ⟩

    rwV : ∀ {n} → Vec Term n → Vec Term n
    rwV ⟦⟧       = ⟦⟧
    rwV (t ◂ ts) = rw t ◂ rwV ts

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
  -- Registering the image (def:cascade: "every node in the image of ρ# is
  -- registered; Σ′ is Σ extended by them")
  --
  -- Ingest is hash-consing, so re-registering a node already present is a
  -- no-op and the fold may visit `support` in ANY order. Under opacity that
  -- was a finding (afad188) needing ingest-tgt-big to express; here it is not
  -- even a question, because no step of the fold has a premise about another
  -- entry's image.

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

  ------------------------------------------------------------------------
  -- The image is present: once h's image is registered anywhere in the fold it
  -- is in the final store, since later steps only add.

  rewritten-func : ∀ h (R₁ R₂ : Recon σ h) → rewritten h R₁ ≡ rewritten h R₂
  rewritten-func h (t₁ , d₁) (t₂ , d₂) with ⇝-func d₁ d₂
  ... | refl = refl

  registerOne-image : ∀ s h (R : Recon σ h) → HashKeyed s →
                      registerOne s h ⊢ hashOf (rewritten h R) ⇝ rewritten h R
  registerOne-image s h R kd with reconDec h
  ... | no ¬R = ⊥-elim (¬R R)
  ... | yes R′ rewrite rewritten-func h R′ R =
        subst (λ g → proj₁ (ingest s (rewritten h R)) ⊢ g ⇝ rewritten h R)
              (ingest-root (rewritten h R) s)
              (ingest-⇝ (rewritten h R) s kd)

  registerAll-image : ∀ s hs h (R : Recon σ h) → HashKeyed s → h ∈ hs →
                      registerAll s hs ⊢ hashOf (rewritten h R) ⇝ rewritten h R
  registerAll-image s (g ∷ hs) h R kd (here refl) =
    ⇝-mono (registerAll-⊑ (registerOne s h) hs (registerOne-keyed s h kd))
           (registerOne-image s h R kd)
  registerAll-image s (g ∷ hs) h R kd (there m) =
    registerAll-image (registerOne s g) hs h R (registerOne-keyed s g kd) m

  ------------------------------------------------------------------------
  -- Σ′, and every RewriteData field
  --
  -- wf′ is one clause now, so Σ′-wf is Σ′-recon. Clause (ii) had no subject
  -- left and clause (iii) was the order ρ recursed on; neither survives
  -- transparency, so the acyclicity transfer and the ρ̂-closure argument that
  -- afad188 built are both gone.

  module _ (fin : Finite σ) where
    open Finite fin

    Σ′ : Store
    Σ′ = registerAll σ support

    Σ′-grows : HashKeyed σ → σ ⊑ Σ′
    Σ′-grows kd = registerAll-⊑ σ support kd

    Σ′-keyed : HashKeyed σ → HashKeyed Σ′
    Σ′-keyed kd = registerAll-keyed σ support kd

    Σ′-recon : HashKeyed σ → ∀ {g} → g ∈dom Σ′ → Recon Σ′ g
    Σ′-recon kd = registerAll-recon σ support kd (WF.recon-total wf)

    Σ′-image : HashKeyed σ → ∀ h (R : Recon σ h) → h ∈dom σ →
               Σ′ ⊢ hashOf (rewritten h R) ⇝ rewritten h R
    Σ′-image kd h R mem = registerAll-image σ support h R kd (complete mem)

    Σ′-wf : HashKeyed σ → WF Σ′
    Σ′-wf kd = record { recon-total = Σ′-recon kd }

------------------------------------------------------------------------
-- thm:migosc clause (c), for any finite well-formed store

rewriteData : ∀ σ (wf : WF σ) (fin : Finite σ) (gold : Hash) (tnew : Term) →
              HashKeyed σ → gold ∈dom σ →
              RewriteData σ gold (hashOf tnew)
rewriteData σ wf fin gold tnew kd mem = record
  { ρ     = R.ρ
  ; σ′    = R.Σ′ fin
  ; grows = R.Σ′-grows fin kd
  ; keyed = R.Σ′-keyed fin
  ; seed  = R.ρ-seed kd mem
  ; wf′   = λ _ kd′ → R.Σ′-wf fin kd′
  }
  where module R = Rho σ wf gold tnew
