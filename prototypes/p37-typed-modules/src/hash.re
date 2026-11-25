/* Hash — BLAKE2B over a tagged, length-prefixed token stream.
 *
 * Same input discipline as p21/p22: every token is tagged, every
 * variable-length payload is length-prefixed, digests are written raw because
 * they are fixed width, and every stream starts with a version token.
 * digestif.ocaml (the pure OCaml backend) is required: the C path fails under
 * js_of_ocaml at runtime. */

type t = string; /* lowercase hex digest */

type token =
  | Tag(int) /* one byte */
  | Nat(int) /* 64-bit big-endian */
  | Text(string) /* 64-bit big-endian length, then the payload */
  | Hashed(t); /* fixed width, so written without a prefix */

let hashing_version: token = Tag(30);

/* After phase 5: the same bytes on every platform. Natively an int has 63
   bits and the loop below is the definition. Under js_of_ocaml an int has 32
   bits, so shifting by 32..56 wrapped and every hash with a number or a
   length in it differed from the native one (the play page refused every
   object a checkout exported). There, the four high bytes are written as a
   63-bit int would have them: zero for n >= 0; for n < 0 the sign bits,
   ff ff ff, and 7f at the top, the 63rd bit being the highest a native int
   has. Native hashes are unchanged. */
let put_u64_be = (buf: Buffer.t, n: int): unit =>
  if (Sys.int_size > 32) {
    for (i in 7 downto 0) {
      Buffer.add_char(buf, Char.chr(n lsr (i * 8) land 0xff));
    };
  } else {
    List.iter(b => Buffer.add_char(buf, Char.chr(b)), n < 0 ? [0x7f, 0xff, 0xff, 0xff] : [0, 0, 0, 0]);
    for (i in 3 downto 0) {
      Buffer.add_char(buf, Char.chr(n lsr (i * 8) land 0xff));
    };
  };

let put_token = (buf: Buffer.t, tok: token): unit =>
  switch (tok) {
  | Tag(b) => Buffer.add_char(buf, Char.chr(b land 0xff))
  | Nat(n) => put_u64_be(buf, n)
  | Text(s) =>
    put_u64_be(buf, String.length(s));
    Buffer.add_string(buf, s);
  | Hashed(h) => Buffer.add_string(buf, h)
  };

/* digest(f) — f writes tokens through the callback it is given. */
let digest = (f: (token => unit) => unit): t => {
  let buf = Buffer.create(256);
  put_token(buf, hashing_version);
  f(put_token(buf));
  Digestif.BLAKE2B.(digest_string(Buffer.contents(buf)) |> to_hex);
};

let equal: (t, t) => bool = String.equal;
let compare: (t, t) => int = String.compare;

let short = (~len=8, h: t): string =>
  "#" ++ String.sub(h, 0, min(len, String.length(h)));
