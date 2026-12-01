/* gnome-dig: persistent arrays, for values the language never mutates.
 *
 * An array is a spine of chunks of `csize` elements (the last one shorter).
 * Reading is O(1): two array indexings. Writing makes a new array that
 * shares every chunk it did not touch: `set` copies the spine and one
 * chunk; `set_many` copies the spine once and each touched chunk once, so a
 * batch of writes to one row of a world costs about a row. Nothing here is
 * ever written after it is made, so an old array stays valid: the language
 * sees values, and the history of a world is as cheap as the chunks it
 * changed.
 *
 * Elements: `Floats` hold floats rounded to IEEE single precision (as
 * JavaScript's Float32Array does, so a twin's arithmetic matches to the bit);
 * `Ints` hold 32-bit ints (wrapped, as arbor's Int is). */

let csize = 1024;

type t('a) = {
  len: int,
  chunks: array(array('a)),
};

let length = a => a.len;

let make = (n: int, x: 'a): t('a) => {
  let n = max(0, n);
  let k = (n + csize - 1) / csize;
  {len: n, chunks: Array.init(k, j => Array.make(min(csize, n - j * csize), x))};
};

let of_list = (xs: list('a)): t('a) => {
  let all = Array.of_list(xs);
  let n = Array.length(all);
  let k = (n + csize - 1) / csize;
  {len: n, chunks: Array.init(k, j => Array.sub(all, j * csize, min(csize, n - j * csize)))};
};

let get = (a: t('a), i: int): option('a) =>
  i < 0 || i >= a.len ? None : Some(a.chunks[i / csize][i mod csize]);

let set = (a: t('a), i: int, x: 'a): option(t('a)) =>
  if (i < 0 || i >= a.len) {
    None;
  } else {
    let chunks = Array.copy(a.chunks);
    let c = Array.copy(chunks[i / csize]);
    c[i mod csize] = x;
    chunks[i / csize] = c;
    Some({len: a.len, chunks});
  };

/* writes in order (a later write to one index wins); None if any index is out of range */
let set_many = (a: t('a), ws: list((int, 'a))): option(t('a)) =>
  if (List.exists(((i, _)) => i < 0 || i >= a.len, ws)) {
    None;
  } else if (ws == []) {
    Some(a);
  } else {
    let chunks = Array.copy(a.chunks);
    let fresh = Array.make(Array.length(chunks), false);
    List.iter(
      ((i, x)) => {
        let j = i / csize;
        if (!fresh[j]) {
          chunks[j] = Array.copy(chunks[j]);
          fresh[j] = true;
        };
        chunks[j][i mod csize] = x;
      },
      ws,
    );
    Some({len: a.len, chunks});
  };

let to_list = (a: t('a)): list('a) => List.concat(Array.to_list(Array.map(Array.to_list, a.chunks)));

let iter = (f, a: t('a)) => Array.iter(Array.iter(f), a.chunks);

let for_all2 = (f, a: t('a), b: t('a)) =>
  a.len == b.len
  && {
    let ok = ref(true);
    Array.iteri((j, c) => Array.iteri((k, x) => if (ok^ && !f(x, b.chunks[j][k])) {ok := false}, c), a.chunks);
    ok^;
  };

/* IEEE single precision, round to nearest even (as Float32Array stores) */
let f32 = (x: float): float => Int32.float_of_bits(Int32.bits_of_float(x));

let wrap32 = (n: int): int => Int32.to_int(Int32.of_int(n));

/* FNV-1a (32-bit) over each element's 4 bytes, little-endian: a JavaScript
   twin computes the same over its typed array's buffer. All in Int32, so it
   is the same natively and under js_of_ocaml (whose ints are 32 bits) */
let fnv_words = (words: (Int32.t => unit) => unit): string => {
  let h = ref(0x811c9dc5l);
  let byte = (w: Int32.t, k) => {
    let b = Int32.logand(Int32.shift_right_logical(w, 8 * k), 0xffl);
    h := Int32.mul(Int32.logxor(h^, b), 0x01000193l);
  };
  words(w => {
    byte(w, 0);
    byte(w, 1);
    byte(w, 2);
    byte(w, 3);
  });
  Printf.sprintf("%08lx", h^);
};

let digest_floats = (a: t(float)): string => fnv_words(emit => iter(x => emit(Int32.bits_of_float(x)), a));

let digest_ints = (a: t(int)): string => fnv_words(emit => iter(x => emit(Int32.of_int(x)), a));
