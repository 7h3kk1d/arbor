{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Part I — the object language (arbor-core §sec:lang)
--
-- Core terms (def:core), well-scopedness (def:closed), and shift /
-- substitution / β-contraction (def:beta). Surface terms too, since they
-- share nothing with the store and belong beside the core syntax.
--
-- decisions.md 2026-08-05 (extrinsic scoping): Term is *not* indexed by a
-- scope level. Scoping is the paper's inductive relation ⊢ₙ t, and
-- closedness is ⊢₀ t, carried as an explicit proof exactly where the paper
-- carries it as a premise (Ingest, wf clause (ii), Bind/Rebind). The reason
-- is the store: storage is shallow and hash-consed, so dom(Σ) holds every
-- subterm ever ingested including open ones (rem:nosort — `Var 1` under a
-- `Lam` is an entry), and reconstruct at such a hash yields an open term. An
-- indexed `Term : ℕ → Set` would force reconstruct's codomain to package an
-- existential level that is not even canonical. α-equivalence is definitional
-- either way: that comes from de Bruijn, not from the indexing, so
-- thm:alpha's (⇐) half stays free.
--
-- NO module parameter. Under reference transparency a deep term mentions no
-- hashes either, so the core syntax is closed over nothing at all — which is a
-- stronger form of prop:namefree than the paper states: not merely "names never
-- reach the core syntax", but "the core syntax is a plain inductive type".
------------------------------------------------------------------------

module Arbor.Core.Syntax where

open import Data.Empty using (⊥-elim)
open import Data.List.Base using (List; []; _∷_; _++_; length)
open import Data.List.Membership.Propositional using (_∈_)
open import Data.List.Relation.Unary.Any using (here; there)
open import Data.List.Membership.Propositional.Properties using (∈-++⁻; ∈-++⁺ˡ; ∈-++⁺ʳ)
open import Data.Nat.Base using (ℕ; zero; suc; _+_; _≤_; _<_; pred; z≤n; s≤s)
open import Data.Nat.Properties
  using (_≤?_; ≤-refl; ≤-trans; ≤-antisym; ≤-pred; <-irrefl; <⇒≤; <⇒≢; ≰⇒>; +-comm)
  renaming (_≟_ to _≟ℕ_)
open import Data.Product using (Σ; _,_; ∃)
open import Data.Sum.Base using (_⊎_; inj₁; inj₂)
open import Relation.Binary.PropositionalEquality
  using (_≡_; _≢_; refl; sym; trans; cong; cong₂; subst)
open import Relation.Nullary.Decidable.Core using (yes; no)

------------------------------------------------------------------------
-- Core terms (def:core)

data Term : Set where
  var : ℕ → Term
  lam : Term → Term
  app : Term → Term → Term

------------------------------------------------------------------------
-- Well-scopedness and closedness (def:closed)
--
-- is scoped at every level — has no subject now, and the shifting it existed to
-- avoid cannot arise.

infix 4 _⊢_
data _⊢_ : ℕ → Term → Set where
  s-var : ∀ {n i} → i < n     → n ⊢ var i
  s-lam : ∀ {n t} → suc n ⊢ t → n ⊢ lam t
  s-app : ∀ {n t u} → n ⊢ t → n ⊢ u → n ⊢ app t u

Closed : Term → Set
Closed t = 0 ⊢ t

------------------------------------------------------------------------
-- Shift, substitution, contraction (def:beta)
--
-- The paper writes one operation ↑(d,c) with d ∈ ℤ. It only ever uses
-- d = 1 and d = -1 (in `beta`), so rather than carry ℤ and truncated
-- subtraction we present the two directions separately: ↑ for ↑(d,c) with
-- d : ℕ, and ↓ for ↑(-1,c). Transcription note, not a semantic change.

↑ : ℕ → ℕ → Term → Term
↑ d c (var k) with c ≤? k
... | yes _ = var (k + d)
... | no  _ = var k
↑ d c (lam t)   = lam (↑ d (suc c) t)
↑ d c (app t u) = app (↑ d c t) (↑ d c u)

↓ : ℕ → Term → Term
↓ c (var k) with c ≤? k
... | yes _ = var (pred k)
... | no  _ = var k
↓ c (lam t)   = lam (↓ (suc c) t)
↓ c (app t u) = app (↓ c t) (↓ c u)

infix 8 [_↦_]_
[_↦_]_ : ℕ → Term → Term → Term
[ j ↦ s ] (var k) with k ≟ℕ j
... | yes _ = s
... | no  _ = var k
[ j ↦ s ] (lam t)   = lam ([ suc j ↦ ↑ 1 0 s ] t)
[ j ↦ s ] (app t u) = app ([ j ↦ s ] t) ([ j ↦ s ] u)

-- beta(t, v) = ↑(-1,0)( [0 ↦ ↑(1,0) v] t ), the TAPL convention.
beta : Term → Term → Term
beta t v = ↓ 0 ([ 0 ↦ ↑ 1 0 v ] t)

------------------------------------------------------------------------
-- References of a term (def:refs)
--
-- GONE. refsT, substRefsD and its congruence / scoping / provenance lemmas all
-- existed to thread membership proofs through reference leaves for the
-- migration rewrite. A term has no reference leaves, so migration substitutes
-- at the SHALLOW level (Arbor.Core.Rewrite) and needs none of it. def:refs is
-- now containment, read off a node's own children (Arbor.Core.Node.children).

-- Surface terms (def:surface) are deliberately NOT here: they mention Name,
-- and this module's parameter list is the mechanized form of prop:namefree.
-- See Arbor.Core.Surface.

------------------------------------------------------------------------
-- Scoping lemmas
--
-- The price of extrinsic scoping (decisions.md 2026-08-05): under intrinsic
-- indexing these would be typing facts. They are the workhorses of
-- beta-closed, and through it of lem:closed-no-stuck and thm:wf's Eval case.

private
  ≤suc : ∀ {m n} → m ≤ n → m ≤ suc n
  ≤suc z≤n       = z≤n
  ≤suc (s≤s m≤n) = s≤s (≤suc m≤n)

-- Scoping is monotone in the binder count.
⊢-mono : ∀ {t m n} → m ≤ n → m ⊢ t → n ⊢ t
⊢-mono le (s-var i<m)  = s-var (≤-trans i<m le)
⊢-mono le (s-lam d)    = s-lam (⊢-mono (s≤s le) d)
⊢-mono le (s-app d₁ d₂) = s-app (⊢-mono le d₁) (⊢-mono le d₂)

-- Shifting at a cutoff at or above the scope level changes nothing that is in
-- scope, so the level is preserved. With n = c = 0 this says a closed term
-- survives ↑ unchanged in level, which is what beta needs of its argument.
↑-preserves : ∀ {t n c d} → n ≤ c → n ⊢ t → n ⊢ ↑ d c t
↑-preserves {c = c} {d} le (s-var {i = k} k<n) with c ≤? k
... | yes c≤k = ⊥-elim (<-irrefl refl (≤-trans (≤-trans k<n le) c≤k))
... | no  _   = s-var k<n
↑-preserves le (s-lam d)     = s-lam (↑-preserves (s≤s le) d)
↑-preserves le (s-app d₁ d₂) = s-app (↑-preserves le d₁) (↑-preserves le d₂)

-- Shifting up by one raises the level by one, whatever the cutoff.
↑¹-scoped : ∀ {t n} c → n ⊢ t → suc n ⊢ ↑ 1 c t
↑¹-scoped {n = n} c (s-var {i = k} k<n) with c ≤? k
... | yes _ = s-var (subst (λ m → m < suc n) (sym (+-comm k 1)) (s≤s k<n))
... | no  _ = s-var (≤suc k<n)
↑¹-scoped c (s-lam d)     = s-lam (↑¹-scoped (suc c) d)
↑¹-scoped c (s-app d₁ d₂) = s-app (↑¹-scoped c d₁) (↑¹-scoped c d₂)

-- Substituting a term of the same level preserves the level.
subst-scoped : ∀ {t s n} j → n ⊢ t → n ⊢ s → n ⊢ [ j ↦ s ] t
subst-scoped {n = n} j (s-var {i = k} k<n) ss with k ≟ℕ j
... | yes _ = ss
... | no  _ = s-var k<n
subst-scoped j (s-lam d)     ss = s-lam (subst-scoped (suc j) d (↑¹-scoped 0 ss))
subst-scoped j (s-app d₁ d₂) ss = s-app (subst-scoped j d₁ ss) (subst-scoped j d₂ ss)

------------------------------------------------------------------------
-- "index j does not occur free"
--
-- Needed because beta shifts down after substituting: ↓ 0 is only
-- level-lowering on a term that no longer mentions index 0, which is exactly
-- what substituting at 0 achieves.

data NotFree : ℕ → Term → Set where
  nf-var : ∀ {j k} → k ≢ j → NotFree j (var k)
  nf-lam : ∀ {j t} → NotFree (suc j) t → NotFree j (lam t)
  nf-app : ∀ {j t u} → NotFree j t → NotFree j u → NotFree j (app t u)

-- Anything in scope under n binders mentions no index at or above n.
scoped-notfree : ∀ {t n j} → n ⊢ t → n ≤ j → NotFree j t
scoped-notfree (s-var k<n)   le = nf-var (<⇒≢ (≤-trans k<n le))
scoped-notfree (s-lam d)     le = nf-lam (scoped-notfree d (s≤s le))
scoped-notfree (s-app d₁ d₂) le = nf-app (scoped-notfree d₁ le) (scoped-notfree d₂ le)

-- Substituting a closed term at j removes j. The substituted term stays closed
-- as the traversal shifts it under binders (↑-preserves with n = c = 0).
subst-notfree : ∀ {s} t j → 0 ⊢ s → NotFree j ([ j ↦ s ] t)
subst-notfree (var k) j ss with k ≟ℕ j
... | yes _  = scoped-notfree ss z≤n
... | no ¬p  = nf-var ¬p
subst-notfree (lam t)   j ss = nf-lam (subst-notfree t (suc j) (↑-preserves z≤n ss))
subst-notfree (app t u) j ss = nf-app (subst-notfree t j ss) (subst-notfree u j ss)

-- Shifting down at n lowers the level, provided n is not free.
↓-scoped : ∀ {t n} → suc n ⊢ t → NotFree n t → n ⊢ ↓ n t
↓-scoped {n = n} (s-var {i = k} k<sn) (nf-var k≢n) with n ≤? k
... | yes n≤k = ⊥-elim (k≢n (≤-antisym (≤-pred k<sn) n≤k))
... | no ¬n≤k = s-var (≰⇒> ¬n≤k)
↓-scoped (s-lam d)     (nf-lam nf)      = s-lam (↓-scoped d nf)
↓-scoped (s-app d₁ d₂) (nf-app nf₁ nf₂) = s-app (↓-scoped d₁ nf₁) (↓-scoped d₂ nf₂)

------------------------------------------------------------------------
-- β-contraction preserves closedness
--
-- The workhorse of lem:closed-no-stuck. Note the shape: the argument is
-- closed, the body is scoped under exactly the one binder being consumed.

beta-closed : ∀ {t v} → 1 ⊢ t → Closed v → Closed (beta t v)
beta-closed {t} {v} st sv =
  ↓-scoped (subst-scoped 0 st (⊢-mono z≤n s′-closed))
           (subst-notfree t 0 s′-closed)
  where
  s′-closed : 0 ⊢ ↑ 1 0 v
  s′-closed = ↑-preserves z≤n sv

------------------------------------------------------------------------
-- References survive the term operations
--
-- Needed to carry "every reference denotes a closed term" through β-reduction
-- (see Arbor.Core.Eval.⇓-closed).

-- The ↑-refs / ↓-refs / subst-refs / beta-refs family is GONE with refsT.
-- It said that shifting, substitution and β neither invent nor lose references,
-- which was the "evaluation cannot manufacture a dangling citation" argument.
-- Under transparency there is nothing to manufacture: a term carries its whole
-- support inline, so cor:no-dangle is a property of ingest alone.
