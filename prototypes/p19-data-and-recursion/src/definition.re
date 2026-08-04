/* A definition is the unit of content-addressed storage: a term node, a type
   node, a label (record-field identity, design/11), or — p19 — a parameterized
   type synonym. The leading sort byte of each encoder ('P' terms, 'T' types,
   'L' labels, 'S' synonyms) keeps the hash spaces disjoint.

   A synonym is the odd one out in exactly one way: it is the only sort that is
   *not* usable where its name appears bare, because it denotes an abbreviation
   rather than a thing of kind `*`. It is a definition anyway — see `syn.re` for
   why that is a smaller claim than it sounds. */

type t =
  | Term(Node.t)
  | Type(Tnode.t)
  | Label(Label.t)
  | Synonym(Syn.t);

let encode = (d: t): string =>
  switch (d) {
  | Term(n) => Node.encode(n)
  | Type(tn) => Tnode.encode(tn)
  | Label(l) => Label.encode(l)
  | Synonym(s) => Syn.encode(s)
  };

let hash = (d: t): Hash.t => Hash.digest_string(encode(d));
