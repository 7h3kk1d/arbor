{-# OPTIONS --safe #-}

------------------------------------------------------------------------
-- Everything the development assumes, in one record
--
--   hashModel  arbor-core def:hash, including (★), over the core signature
--   Name       def:ns — "an opaque string type"
--   Time       def:history — the clock, left abstract
--
-- Nothing here is postulated: Arbor.Core.Model exhibits an inhabitant, so no
-- theorem in this library is vacuous.
------------------------------------------------------------------------

module Arbor.Core.Params where

open import Arbor.Core.Node using (Node)
open import Arbor.Hash using (HashModel)

open import Relation.Binary.Definitions using (DecidableEquality)

record Params : Set₁ where
  field
    hashModel : HashModel Node
    Name      : Set
    _≟N_      : DecidableEquality Name
    Time      : Set
