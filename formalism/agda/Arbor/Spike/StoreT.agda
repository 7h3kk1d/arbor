{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- SPIKE (2026-08-24): the store layer under reference transparency
--
-- Ports the load-bearing parts of Arbor.Generic.{Syntax,Store,Rewrite} to a
-- signature with no reference arity, to find out what transparency costs and
-- what it buys BEFORE committing (the b552376 pattern). Not in Everything.agda.
------------------------------------------------------------------------

open import Arbor.Spike.SigT using (SigT)
open import Arbor.Hash using (HashModel)

module Arbor.Spike.StoreT (Σg : SigT) where

open SigT Σg public

open import Data.List.Base using (List; []; _∷_; _++_)
open import Data.Maybe.Base using (Maybe; just; nothing)
open import Data.Nat.Base using (ℕ)
open import Data.Product using (_×_; _,_; ∃; ∃-syntax)
open import Data.Vec.Base using (Vec) renaming ([] to ⟦⟧; _∷_ to _◂_)
open import Relation.Binary.PropositionalEquality
  using (_≡_; refl; sym; trans; cong; cong₂)

------------------------------------------------------------------------
-- FINDING 1. The node loses a field; Term loses Hash entirely.

record Node (H : Set) : Set where
  constructor node
  field
    shape : Shape
    chil  : Vec H (arity shape)

node-shape : ∀ {H} {n m : Node H} → n ≡ m → Node.shape n ≡ Node.shape m
node-shape refl = refl

node-chil : ∀ {H s} {cs cs′ : Vec H (arity s)} →
            node s cs ≡ node s cs′ → cs ≡ cs′
node-chil refl = refl

-- Under opacity this had to sit inside `module WithHash (Hash : Set)`, because
-- reference children stayed hashes. Transparency removes the only place a deep
-- term mentioned a hash, so Term is a plain tree over Shape.
data Term : Set where
  ⟨_,_⟩ : (s : Shape) → Vec Term (arity s) → Term

module WithHM (HM : HashModel Node) where

  open HashModel HM using (Hash; hash; hash-inj; _≟_)

  hashOf  : Term → Hash
  hashOfV : ∀ {n} → Vec Term n → Vec Hash n
  hashOf ⟨ s , ts ⟩ = hash (node s (hashOfV ts))
  hashOfV ⟦⟧       = ⟦⟧
  hashOfV (t ◂ ts) = hashOf t ◂ hashOfV ts

  ------------------------------------------------------------------------
  -- FINDING 2. thm:alpha survives, one argument shorter.

  hashOf-inj  : ∀ t u → hashOf t ≡ hashOf u → t ≡ u
  hashOfV-inj : ∀ {n} (ts us : Vec Term n) → hashOfV ts ≡ hashOfV us → ts ≡ us
  hashOf-inj ⟨ s , ts ⟩ ⟨ s′ , us ⟩ e with node-shape (hash-inj e)
  ... | refl = cong (λ vs → ⟨ s , vs ⟩) (hashOfV-inj ts us (node-chil (hash-inj e)))
  hashOfV-inj ⟦⟧       ⟦⟧       e = refl
  hashOfV-inj (t ◂ ts) (u ◂ us) e =
    cong₂ _◂_ (hashOf-inj t u (head≡ e)) (hashOfV-inj ts us (tail≡ e))
    where
    head≡ : ∀ {n} {a b : Hash} {xs ys : Vec Hash n} → (a ◂ xs) ≡ (b ◂ ys) → a ≡ b
    head≡ refl = refl
    tail≡ : ∀ {n} {a b : Hash} {xs ys : Vec Hash n} → (a ◂ xs) ≡ (b ◂ ys) → xs ≡ ys
    tail≡ refl = refl

  ------------------------------------------------------------------------
  -- Reconstruction, unchanged in shape.

  Store : Set
  Store = Hash → Maybe (Node Hash)

  infix 4 _⊢_⇝_
  data _⊢_⇝_  (σ : Store) : Hash → Term → Set
  data _⊢_⇝*_ (σ : Store) : ∀ {n} → Vec Hash n → Vec Term n → Set

  data _⊢_⇝_ σ where
    rec : ∀ {h s} {cs : Vec Hash (arity s)} {ts} →
          σ h ≡ just (node s cs) → σ ⊢ cs ⇝* ts → σ ⊢ h ⇝ ⟨ s , ts ⟩

  data _⊢_⇝*_ σ where
    []  : σ ⊢ ⟦⟧ ⇝* ⟦⟧
    _∷_ : ∀ {n h t} {hs : Vec Hash n} {ts} →
          σ ⊢ h ⇝ t → σ ⊢ hs ⇝* ts → σ ⊢ (h ◂ hs) ⇝* (t ◂ ts)

  ------------------------------------------------------------------------
  -- FINDING 3 (the payload). The migration rewrite is STRUCTURAL recursion.
  --
  -- Generic/Rewrite.agda builds ρ by WELL-FOUNDED recursion on def:wf clause
  -- (iii)'s reference-graph accessibility, and afad188's acyclicity argument
  -- follows edges forward through it. Under transparency a deep term is a
  -- finite tree with no indirection, so the rewrite is ordinary structural
  -- recursion: no Acc, no accessibility argument, and no ρ-irrelevance lemma
  -- (which existed only because Acc is propositional up to funext, which
  -- --safe does not provide).

  rewriteT : (Hash → Maybe Term) → Term → Term
  rewriteV : ∀ {n} → (Hash → Maybe Term) → Vec Term n → Vec Term n
  rewriteT f t@(⟨ s , ts ⟩) with f (hashOf t)
  ... | just t′ = t′
  ... | nothing = ⟨ s , rewriteV f ts ⟩
  rewriteV f ⟦⟧       = ⟦⟧
  rewriteV f (t ◂ ts) = rewriteT f t ◂ rewriteV f ts

  -- rewriteT is a TOTAL FUNCTION, defined by pattern matching, where the
  -- opaque-Ref version is a well-founded construction. That is the difference
  -- between thm:migosc clause (c) being a value and being projected out of a
  -- record assembled by rewriteData.

  ------------------------------------------------------------------------
  -- FINDING 4. `callers` becomes containment, derivable and decidable-shaped.

  subterms  : Term → List Hash
  subtermsV : ∀ {n} → Vec Term n → List Hash
  subterms t@(⟨ s , ts ⟩) = hashOf t ∷ subtermsV ts
  subtermsV ⟦⟧       = []
  subtermsV (t ◂ ts) = subterms t ++ subtermsV ts
