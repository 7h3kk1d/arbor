{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- SPIKE (2026-08-24): the signature under reference transparency
--
-- Arbor.Sig with rArity removed. Under transparency there is no reference
-- shape, so there are no reference children, so a shape has ONE arity.
-- Not imported by Everything.agda; `make check` is unaffected.
------------------------------------------------------------------------

module Arbor.Spike.SigT where

open import Data.Nat.Base using (ℕ)

record SigT : Set₁ where
  field
    Shape : Set
    arity : Shape → ℕ
