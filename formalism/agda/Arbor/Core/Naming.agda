{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Part III — the namespace (arbor-core §sec:naming)
--
-- The namespace (def:ns), resolution (def:resolve), elaboration (def:elab),
-- and printing (def:print).
--
-- Resolution is the substrate primitive: exact lookup, two outcomes. p9/p11
-- do implement dotted-suffix resolution with an Ambiguous error, but at the
-- *editing* layer; decisions.md 2026-07-23 records that divergence and keeps
-- this judgment two-valued.
--
-- Elaboration is a partial function (the two identifier rules are disjoint:
-- el-bound takes the LEAST index, el-free requires x ∉ Γ). Printing is
-- deliberately a *relation* — p-lam picks any binder name, p-ref any alias —
-- whose leaf side conditions silently reject capturing choices.
--
-- BOTH JUDGMENTS NOW MENTION THE STORE, and that is the substantive effect of
-- reference transparency here. A free identifier used to elaborate to `ref h`,
-- a leaf that named its definition; there is no such leaf now, so `x`
-- elaborates to the RECONSTRUCTION of what x resolves to — it inlines. Dually,
-- printing may render any subterm as a name, provided that subterm is what the
-- name resolves to. Re-abbreviation is therefore a printing concern driven by
-- the namespace, which is the whole mechanism transparency needs and the reason
-- inlining loses nothing a reader can see.
--
-- prop:print-elab is unaffected: both rules carry the same reconstruction
-- premise, so print-then-elaborate still returns the very term.
------------------------------------------------------------------------

open import Arbor.Core.Params using (Params)

module Arbor.Core.Naming (P : Params) where

open import Arbor.Core.Eval P public

open import Arbor.Core.Surface Name public
import Arbor.Prelude

-- A second instantiation of the map module: the namespace and the binding
-- history are keyed by Name, the store and the aspects by Hash.
module MN = Arbor.Prelude.Map _≟N_

open import Data.List.Base using (List; []; _∷_; length; _++_)
open import Data.List.Membership.Propositional using (_∈_; _∉_)
open import Data.List.Membership.Propositional.Properties using (∈-++⁻)
open import Data.List.Relation.Unary.Any using (here; there)
open import Data.Maybe.Base using (Maybe; just; nothing)
open import Data.Nat.Base using (ℕ; zero; suc; _<_; s≤s; z≤n)
open import Data.Product using (_×_; _,_; ∃; ∃-syntax; proj₁; proj₂)
open import Data.Sum.Base using (inj₁; inj₂)
open import Data.Empty using (⊥-elim)
open import Relation.Binary.PropositionalEquality
  using (_≡_; _≢_; refl; sym; trans; cong; cong₂; subst)
open import Arbor.Prelude using (just-inj)

------------------------------------------------------------------------
-- The namespace (def:ns)
--
-- "Functional in the name (a name resolves to at most one hash) but not
-- injective (aliases — several names for one hash — are free)."

Namespace : Set
Namespace = MN.PMap Hash

-- Resolution (def:resolve).
Resolves : Namespace → Name → Hash → Set
Resolves ν x h = ν x ≡ just h

bindName : Namespace → Name → Hash → Namespace
bindName ν x h = MN._[_↦_] ν x h

unbindName : Namespace → Name → Namespace
unbindName ν x = MN._∖_ ν x

------------------------------------------------------------------------
-- "the least index i with Γ(i) = x"
--
-- This is what makes shadowing unambiguous (λx.λx. x elaborates only to
-- lam (lam (var 0))) and the two identifier rules disjoint.

data FirstIdx (x : Name) : List Name → ℕ → Set where
  fst-here  : ∀ {Γ} → FirstIdx x (x ∷ Γ) 0
  fst-there : ∀ {y Γ i} → y ≢ x → FirstIdx x Γ i → FirstIdx x (y ∷ Γ) (suc i)

firstIdx-< : ∀ {x Γ i} → FirstIdx x Γ i → i < length Γ
firstIdx-< fst-here        = s≤s z≤n
firstIdx-< (fst-there _ f) = s≤s (firstIdx-< f)

-- The least index is unique, and it witnesses membership. Together these make
-- el-bound and el-free disjoint, which is what def:elab means by "elaboration
-- is a partial function".
firstIdx-func : ∀ {x Γ i j} → FirstIdx x Γ i → FirstIdx x Γ j → i ≡ j
firstIdx-func fst-here          fst-here          = refl
firstIdx-func fst-here          (fst-there ¬p _)  = ⊥-elim (¬p refl)
firstIdx-func (fst-there ¬p _)  fst-here          = ⊥-elim (¬p refl)
firstIdx-func (fst-there _ f)   (fst-there _ g)   = cong suc (firstIdx-func f g)

firstIdx-∈ : ∀ {x Γ i} → FirstIdx x Γ i → x ∈ Γ
firstIdx-∈ fst-here        = here refl
firstIdx-∈ (fst-there _ f) = there (firstIdx-∈ f)

------------------------------------------------------------------------
-- Elaboration: surface → core (def:elab)

data Elab (σ : Store) (ν : Namespace) : List Name → Surface → Term → Set where
  el-bound : ∀ {Γ x i} → FirstIdx x Γ i →
             Elab σ ν Γ (svar x) (var i)
  el-free  : ∀ {Γ x h t} → x ∉ Γ → Resolves ν x h → σ ⊢ h ⇝ t →
             Elab σ ν Γ (svar x) t
  el-lam   : ∀ {Γ x s t} → Elab σ ν (x ∷ Γ) s t →
             Elab σ ν Γ (slam x s) (lam t)
  el-app   : ∀ {Γ s₁ s₂ t₁ t₂} → Elab σ ν Γ s₁ t₁ → Elab σ ν Γ s₂ t₂ →
             Elab σ ν Γ (sapp s₁ s₂) (app t₁ t₂)

------------------------------------------------------------------------
-- Printing: core → surface (def:print)

data Print (σ : Store) (ν : Namespace) : List Name → Term → Surface → Set where
  p-var : ∀ {Δ x i} → FirstIdx x Δ i →
          Print σ ν Δ (var i) (svar x)
  p-ref : ∀ {Δ x h t} → x ∉ Δ → Resolves ν x h → σ ⊢ h ⇝ t →
          Print σ ν Δ t (svar x)
  p-lam : ∀ {Δ x t s} → Print σ ν (x ∷ Δ) t s →
          Print σ ν Δ (lam t) (slam x s)
  p-app : ∀ {Δ t₁ t₂ s₁ s₂} → Print σ ν Δ t₁ s₁ → Print σ ν Δ t₂ s₂ →
          Print σ ν Δ (app t₁ t₂) (sapp s₁ s₂)

------------------------------------------------------------------------
-- Printing inverts to elaboration (prop:print-elab)
--
-- "Whatever rendering the printer chooses, re-resolving it recovers exactly
-- the stored term." Each P rule's side condition is precisely the matching El
-- rule's premise, so the induction is a rule-for-rule rename.

print-elab : ∀ {σ ν Δ t s} → Print σ ν Δ t s → Elab σ ν Δ s t
print-elab (p-var f)      = el-bound f
print-elab (p-ref nx r d) = el-free nx r d
print-elab (p-lam p)     = el-lam (print-elab p)
print-elab (p-app p₁ p₂) = el-app (print-elab p₁) (print-elab p₂)

------------------------------------------------------------------------
-- Elaboration discharges the ingest premises (lem:elab-premises)
--
-- "A top-level elaboration produces a closed term all of whose references
-- lie in ran(N) — under a coherent configuration these are exactly the
-- premises of the Ingest transition."

-- Names denote closed stored terms. Under opacity wf clause (ii) did this work;
-- it is a NAMESPACE invariant now, which is where Bind's premise put it all
-- along (def:transitions: naming a closed stored term is the only assertion of
-- definition-hood).
NamesClosed : Store → Namespace → Set
NamesClosed σ ν = ∀ {x h} → Resolves ν x h → ClosedIn σ h

elab-scoped : ∀ {σ ν Γ s t} → NamesClosed σ ν → Elab σ ν Γ s t → length Γ ⊢ t
elab-scoped nc (el-bound f)   = s-var (firstIdx-< f)
elab-scoped nc (el-free _ r d) with nc r
... | (t′ , d′ , c′) = ⊢-mono z≤n (subst (0 ⊢_) (⇝-func d′ d) c′)
elab-scoped nc (el-lam d)     = s-lam (elab-scoped nc d)
elab-scoped nc (el-app d₁ d₂) = s-app (elab-scoped nc d₁) (elab-scoped nc d₂)

-- elab-refs is GONE. It said every reference of an elaborated term is in the
-- namespace's range — cor:no-dangle's elaboration half. A term has no
-- references, so there is nothing to be in range; what the corollary now needs
-- is NamesClosed above, and it is an invariant rather than a lemma.

elab-func : ∀ {σ ν Γ s t t′} → Elab σ ν Γ s t → Elab σ ν Γ s t′ → t ≡ t′
elab-func (el-bound f)   (el-bound g)    = cong var (firstIdx-func f g)
elab-func (el-bound f)   (el-free nx _ _) = ⊥-elim (nx (firstIdx-∈ f))
elab-func (el-free nx _ _) (el-bound f)  = ⊥-elim (nx (firstIdx-∈ f))
elab-func (el-free _ r₁ d₁) (el-free _ r₂ d₂) with just-inj (trans (sym r₁) r₂)
... | refl = ⇝-func d₁ d₂
elab-func (el-lam d₁)    (el-lam d₂)     = cong lam (elab-func d₁ d₂)
elab-func (el-app a₁ b₁) (el-app a₂ b₂)  =
  cong₂ app (elab-func a₁ a₂) (elab-func b₁ b₂)

------------------------------------------------------------------------
-- Elaboration and printing are inverse rule-for-rule (prop:elab-print)
--
-- print-elab's converse. Together they say the two judgments are the same
-- relation read in opposite directions, which makes the *existence* half of
-- prop:elab-print immediate: the printer can always return the very surface
-- term the elaboration came from.
--
-- FINDING (2026-08-05): the paper guards prop:elab-print with "every reference
-- in t has a name outside Γ". That premise is redundant — an Elab derivation
-- already witnesses it at every el-free leaf, which is exactly what p-ref
-- needs. Worth noting because with Name abstract there is no fresh-name supply,
-- so a proof that had to *choose* binder names (as the paper's sketch does:
-- "choosing binder names away from the finitely many aliases the subterm's
-- references need") would not go through at all. Reusing s avoids the issue.

elab-print : ∀ {σ ν Γ s t} → Elab σ ν Γ s t → Print σ ν Γ t s
elab-print (el-bound f)    = p-var f
elab-print (el-free nx r d) = p-ref nx r d
elab-print (el-lam d)      = p-lam (elab-print d)
elab-print (el-app d₁ d₂)  = p-app (elab-print d₁) (elab-print d₂)
