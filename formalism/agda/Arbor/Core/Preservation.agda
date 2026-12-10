{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Coherence preservation (arbor-core thm:wf)
--
-- The store half — that ingest leaves the store well-formed, clause by clause —
-- is proved once over any signature in Arbor.Generic.Preservation and arrives
-- here by instantiation. What remains is everything the generic layer cannot
-- see: the namespace, the binding history, the cache, and the assembly of the
-- six transitions into coherence preservation.
------------------------------------------------------------------------

open import Arbor.Core.Params using (Params)

module Arbor.Core.Preservation (P : Params) where

open import Arbor.Core.Config P public

open import Arbor.Core.Node using (coreSig)
open import Arbor.Generic.Preservation coreSig (Params.hashModel P) using (module WithClosed)
open WithClosed Closed public
  using (ClosedIn→∈dom; ingest-tgt-big; ingest-wf)

open import Arbor.Hash using (HashModel)
open HashModel hashModel using (_≟_)

open import Data.List.Base using (List; []; _∷_)
open import Data.List.Membership.Propositional using (_∈_)
open import Data.List.Relation.Unary.All using (All; []; _∷_)
open import Data.List.Relation.Unary.Any using (here; there)
open import Data.Maybe.Base using (just; nothing)
open import Data.Product using (_×_; _,_; ∃-syntax; proj₁; proj₂)
open import Data.Sum.Base using (_⊎_; inj₁; inj₂)
open import Relation.Binary.PropositionalEquality
  using (_≡_; refl; sym; subst; subst₂)
open import Relation.Nullary.Decidable.Core using (Dec; yes; no)

------------------------------------------------------------------------
-- Naming and history

-- History coherence survives a bind/rebind: the appended event's Maybe-Hash is
-- exactly the new binding.
bind-histcoh : ∀ {ν η x h τ} → HistCoherent ν η →
               HistCoherent (bindName ν x h) (appendEvent η x (just h , τ))
bind-histcoh {ν} {η} {x} {h} {τ} hc y = go y (y ≟N x)
  where
  go : ∀ y′ → Dec (y′ ≡ x) →
       Head (events (appendEvent η x (just h , τ)) y′) (bindName ν x h y′)
  go _  (yes refl) = subst₂ Head (sym (events-hit η x (just h , τ)))
                                 (sym (MN.lookup-hit ν x h)) head-cons
  go y′ (no ¬p)    = subst₂ Head (sym (events-miss η (just h , τ) ¬p))
                                 (sym (MN.lookup-miss ν {x} {y′} h ¬p)) (hc y′)

-- And an unbind: the tombstone's ⊥ matches the name's absence.
unbind-histcoh : ∀ {ν η x τ} → HistCoherent ν η →
                 HistCoherent (unbindName ν x) (appendEvent η x (nothing , τ))
unbind-histcoh {ν} {η} {x} {τ} hc y = go y (y ≟N x)
  where
  go : ∀ y′ → Dec (y′ ≡ x) →
       Head (events (appendEvent η x (nothing , τ)) y′) (unbindName ν x y′)
  go _  (yes refl) = subst₂ Head (sym (events-hit η x (nothing , τ)))
                                 (sym (MN.remove-hit ν x)) head-cons
  go y′ (no ¬p)    = subst₂ Head (sym (events-miss η (nothing , τ) ¬p))
                                 (sym (MN.remove-miss ν {x} {y′} ¬p)) (hc y′)

-- Appending a bind event keeps every recorded hash closed.
append-hist-closed :
  ∀ {σ} η x h τ →
  (∀ {y g τ′} → (just g , τ′) ∈ events η y → ClosedIn σ g) →
  ClosedIn σ h →
  ∀ {y g τ′} → (just g , τ′) ∈ events (appendEvent η x (just h , τ)) y →
  ClosedIn σ g
append-hist-closed {σ} η x h τ old cl {y} {g} {τ′} mem = go y (y ≟N x) mem
  where
  go : ∀ y′ → Dec (y′ ≡ x) →
       (just g , τ′) ∈ events (appendEvent η x (just h , τ)) y′ → ClosedIn σ g
  go _ (yes refl) m
    with subst (λ es → (just g , τ′) ∈ es) (events-hit η x (just h , τ)) m
  ...  | here refl = cl
  ...  | there m′  = old m′
  go y′ (no ¬p) m = old (subst (λ es → (just g , τ′) ∈ es) (events-miss η (just h , τ) ¬p) m)

-- Appending a tombstone cannot introduce a hash at all.
append-hist-closed-⊥ :
  ∀ {σ} η x τ →
  (∀ {y g τ′} → (just g , τ′) ∈ events η y → ClosedIn σ g) →
  ∀ {y g τ′} → (just g , τ′) ∈ events (appendEvent η x (nothing , τ)) y →
  ClosedIn σ g
append-hist-closed-⊥ {σ} η x τ old {y} {g} {τ′} mem = go y (y ≟N x) mem
  where
  go : ∀ y′ → Dec (y′ ≡ x) →
       (just g , τ′) ∈ events (appendEvent η x (nothing , τ)) y′ → ClosedIn σ g
  go _ (yes refl) m
    with subst (λ es → (just g , τ′) ∈ es) (events-hit η x (nothing , τ)) m
  ...  | there m′ = old m′
  go y′ (no ¬p) m = old (subst (λ es → (just g , τ′) ∈ es) (events-miss η (nothing , τ) ¬p) m)

------------------------------------------------------------------------
-- The atomic bundle is a fold of binds, so each property is an induction on it

multiRebind-histcoh : ∀ ν η τ U → HistCoherent ν η →
                      HistCoherent (proj₁ (multiRebind ν η τ U))
                                   (proj₂ (multiRebind ν η τ U))
multiRebind-histcoh ν η τ []             hc = hc
multiRebind-histcoh ν η τ ((x , h) ∷ bs) hc =
  multiRebind-histcoh _ _ τ bs (bind-histcoh hc)

multiRebind-names : ∀ {σ} ν η τ U →
                    (∀ {x h} → ν x ≡ just h → ClosedIn σ h) →
                    All (λ p → ClosedIn σ (proj₂ p)) U →
                    ∀ {x h} → proj₁ (multiRebind ν η τ U) x ≡ just h → ClosedIn σ h
multiRebind-names ν η τ []             nc []         eq = nc eq
multiRebind-names ν η τ ((x , h) ∷ bs) nc (cl ∷ cls) eq =
  multiRebind-names _ _ τ bs one-bind cls eq
  where
  one-bind : ∀ {y g} → bindName ν x h y ≡ just g → ClosedIn _ g
  one-bind e with MN.update-split ν x h e
  ... | inj₁ (_ , refl) = cl
  ... | inj₂ old        = nc old

multiRebind-hist : ∀ {σ} ν η τ U →
                   (∀ {x g τ′} → (just g , τ′) ∈ events η x → ClosedIn σ g) →
                   All (λ p → ClosedIn σ (proj₂ p)) U →
                   ∀ {x g τ′} → (just g , τ′) ∈ events (proj₂ (multiRebind ν η τ U)) x →
                   ClosedIn σ g
multiRebind-hist ν η τ []             hc []         mem = hc mem
multiRebind-hist ν η τ ((x , h) ∷ bs) hc (cl ∷ cls) mem =
  multiRebind-hist _ _ τ bs (append-hist-closed η x h τ hc cl) cls mem

------------------------------------------------------------------------
-- Cache soundness is preserved (the content of cor:cache)

cache-preserved : ∀ {C C′} → Coherent C → C ⟶ C′ →
                  CacheSound (store C′) (cache C′)
cache-preserved coh (t-ingest {σ = σ} {t = t} _ _) =
  CacheSound-mono (ingest-⊑ t σ (Coherent.keyed coh)) (Coherent.cache-sound coh)
cache-preserved coh (t-bind _ _)            = Coherent.cache-sound coh
cache-preserved coh (t-rebind _)            = Coherent.cache-sound coh
cache-preserved coh (t-unbind _)            = Coherent.cache-sound coh
cache-preserved coh (t-migrate R _ _ _ _ _) =
  CacheSound-mono (RewriteData.grows R) (Coherent.cache-sound coh)
-- The Eval case is the only one with content: the freshly written entry must be
-- sound, which is ingest-⇝ ("the value it ingested reconstructs to itself"),
-- and the pre-existing entries must survive, which is CacheSound-mono.
cache-preserved coh (t-eval {σ = σ} {ε = ε} {h = h} {v = v} _ d _) = fresh
  where
  kd   = Coherent.keyed coh
  σ′   = proj₁ (ingest σ v)
  hv   = proj₂ (ingest σ v)
  grow = ingest-⊑ v σ kd

  fresh : CacheSound σ′ (ε [ h ↦ hv ])
  fresh {h″} {hv″} eq with M.update-split ε h hv eq
  ... | inj₁ (refl , refl) = v , ingest-⇝ v σ kd , ⇓-mono grow d
  ... | inj₂ old with Coherent.cache-sound coh old
  ...   | (w , r , dd) = w , ⇝-mono grow r , ⇓-mono grow dd

------------------------------------------------------------------------
-- Coherence preservation (thm:wf)

coherent-preserved : ∀ {C C′} → Coherent C → C ⟶ C′ → Coherent C′

coherent-preserved coh ing@(t-ingest {σ = σ} {t = t} ct rc) = record
  { wf           = ingest-wf t σ kd (Coherent.wf coh) rc
  ; keyed        = ingest-keyed t σ kd
  ; names-closed = λ eq  → ClosedIn-mono grow (Coherent.names-closed coh eq)
  ; hist-closed  = λ mem → ClosedIn-mono grow (Coherent.hist-closed coh mem)
  ; hist-coh     = Coherent.hist-coh coh
  ; cache-sound  = cache-preserved coh ing
  }
  where
  kd   = Coherent.keyed coh
  grow = ingest-⊑ t σ kd

coherent-preserved coh ev@(t-eval {σ = σ} {h = h} {v = v} cl d fresh) = record
  { wf           = ingest-wf v σ kd (Coherent.wf coh) rcv
  ; keyed        = ingest-keyed v σ kd
  ; names-closed = λ eq  → ClosedIn-mono grow (Coherent.names-closed coh eq)
  ; hist-closed  = λ mem → ClosedIn-mono grow (Coherent.hist-closed coh mem)
  ; hist-coh     = Coherent.hist-coh coh
  ; cache-sound  = cache-preserved coh ev
  }
  where
  kd   = Coherent.keyed coh
  grow = ingest-⊑ v σ kd
  -- This is where the corrected lem:closed-no-stuck earns the closed_Σ(h)
  -- premise: without it there is no RefsClosed to feed ⇓-closed.
  rcref : RefsClosed σ (ref h)
  rcref mem = subst (ClosedIn σ) (sym (one mem)) cl
  rcv : ∀ {r} → r ∈ refsT v → ClosedIn σ r
  rcv = proj₂ (⇓-closed (Coherent.wf coh) s-ref rcref d)

coherent-preserved coh (t-bind {ν = ν} {x = x} {h = h} {τ = τ} fr cl) = record
  { wf           = Coherent.wf coh
  ; keyed        = Coherent.keyed coh
  ; names-closed = names′
  ; hist-closed  = append-hist-closed _ x h τ (Coherent.hist-closed coh) cl
  ; hist-coh     = bind-histcoh (Coherent.hist-coh coh)
  ; cache-sound  = Coherent.cache-sound coh
  }
  where
  names′ : ∀ {y g} → bindName ν x h y ≡ just g → ClosedIn _ g
  names′ e with MN.update-split ν x h e
  ... | inj₁ (_ , refl) = cl
  ... | inj₂ old        = Coherent.names-closed coh old

coherent-preserved coh (t-rebind {ν = ν} {x = x} {h = h} {τ = τ} cl) = record
  { wf           = Coherent.wf coh
  ; keyed        = Coherent.keyed coh
  ; names-closed = names′
  ; hist-closed  = append-hist-closed _ x h τ (Coherent.hist-closed coh) cl
  ; hist-coh     = bind-histcoh (Coherent.hist-coh coh)
  ; cache-sound  = Coherent.cache-sound coh
  }
  where
  names′ : ∀ {y g} → bindName ν x h y ≡ just g → ClosedIn _ g
  names′ e with MN.update-split ν x h e
  ... | inj₁ (_ , refl) = cl
  ... | inj₂ old        = Coherent.names-closed coh old

coherent-preserved coh (t-unbind {ν = ν} {x = x} {τ = τ} bound) = record
  { wf           = Coherent.wf coh
  ; keyed        = Coherent.keyed coh
  ; names-closed = λ e → Coherent.names-closed coh (proj₂ (MN.remove-split ν x e))
  ; hist-closed  = append-hist-closed-⊥ _ x τ (Coherent.hist-closed coh)
  ; hist-coh     = unbind-histcoh (Coherent.hist-coh coh)
  ; cache-sound  = Coherent.cache-sound coh
  }

coherent-preserved coh mig@(t-migrate {ν = ν} {η = η} {τ = τ} R U bound clnew inU all) =
  record
  { wf           = RewriteData.wf′ R (Coherent.wf coh) (Coherent.keyed coh)
  ; keyed        = RewriteData.keyed R (Coherent.keyed coh)
  ; names-closed = multiRebind-names ν η τ U oldNames all
  ; hist-closed  = multiRebind-hist ν η τ U oldHist all
  ; hist-coh     = multiRebind-histcoh ν η τ U (Coherent.hist-coh coh)
  ; cache-sound  = cache-preserved coh mig
  }
  where
  grow = RewriteData.grows R

  oldNames : ∀ {y g} → ν y ≡ just g → ClosedIn (RewriteData.σ′ R) g
  oldNames eq = ClosedIn-mono grow (Coherent.names-closed coh eq)

  oldHist : ∀ {y g τ′} → (just g , τ′) ∈ events η y → ClosedIn (RewriteData.σ′ R) g
  oldHist mem = ClosedIn-mono grow (Coherent.hist-closed coh mem)

