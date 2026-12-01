/* p36, after phase 8: floats that are the same on every platform.
 *
 * Natively and under js_of_ocaml a float is an IEEE 754 double, and the
 * operations kept here are the ones IEEE rounds exactly everywhere: + - * /,
 * square root, comparison, conversion from Int, and truncation, floor and
 * rounding. Sine, exp and log are left out: libm and JavaScript's Math do not
 * agree on their last bits.
 *
 *   bits     the 64-bit pattern (every NaN is one canonical NaN), through
 *            Int64, which js_of_ocaml emulates exactly; hashing uses it
 *   show     the first of 15, 16, 17 significant digits that reads back to
 *            the same bits (correctly rounded on both; checked by
 *            webcheck/, run natively and under node, on ~1200 floats)
 *   parse    decimal syntax only (sign, digits, a fraction, an exponent),
 *            checked here before float_of_string, whose other syntaxes
 *            (hex, underscores) the platforms may not share
 *   to_int   truncate / floor / round-half-even into Int's 32 bits, or None
 *            outside them (int_of_float wraps differently on each platform) */

let canonical_nan = Int64.of_string("0x7FF8000000000000");

let bits = (x: float): Int64.t => Float.is_nan(x) ? canonical_nan : Int64.bits_of_float(x);

/* the eight bytes, most significant first */
let bytes = (x: float): list(int) => {
  let b = bits(x);
  List.init(8, i => Int64.to_int(Int64.logand(Int64.shift_right_logical(b, 8 * (7 - i)), 0xFFL)));
};

let same = (x, y) => Int64.equal(bits(x), bits(y));

let show = (x: float): string =>
  if (Float.is_nan(x)) {
    "nan";
  } else if (x == Float.infinity) {
    "inf";
  } else if (x == Float.neg_infinity) {
    "-inf";
  } else {
    let tries = [Printf.sprintf("%.15g", x), Printf.sprintf("%.16g", x), Printf.sprintf("%.17g", x)];
    let s = Option.value(List.find_opt(s => same(float_of_string(s), x), tries), ~default=List.nth(tries, 2));
    /* a float always shows as one: 3 is "3.0" */
    String.contains(s, '.') || String.contains(s, 'e') ? s : s ++ ".0";
  };

let is_digit = c => c >= '0' && c <= '9';

/* decimal syntax only: [-+]digits[.digits][(e|E)[-+]digits] */
let decimal = (s: string): bool => {
  let n = String.length(s);
  let i = ref(0);
  let digits = () => {
    let start = i^;
    while (i^ < n && is_digit(s.[i^])) {
      incr(i);
    };
    i^ > start;
  };
  if (i^ < n && (s.[i^] == '-' || s.[i^] == '+')) {
    incr(i);
  };
  let whole = digits();
  let frac =
    if (i^ < n && s.[i^] == '.') {
      incr(i);
      digits();
    } else {
      false;
    };
  let ok_exp =
    if (i^ < n && (s.[i^] == 'e' || s.[i^] == 'E')) {
      incr(i);
      if (i^ < n && (s.[i^] == '-' || s.[i^] == '+')) {
        incr(i);
      };
      digits();
    } else {
      true;
    };
  (whole || frac) && ok_exp && i^ == n;
};

let parse = (s: string): option(float) => decimal(s) ? Some(float_of_string(s)) : None;

let min_int = (-2147483648.0);
let max_int = 2147483647.0;

let in_range = r => Float.is_integer(r) && r >= min_int && r <= max_int;

/* round half to even, from operations IEEE makes exact */
let round_even = (x: float): float => {
  let r = Float.round(x);
  Float.abs(x -. Float.trunc(x)) == 0.5 ? 2.0 *. Float.round(x /. 2.0) : r;
};

let to_int = (f: float => float, x: float): option(int) => {
  let r = f(x);
  in_range(r) ? Some(int_of_float(r)) : None;
};

/* p38: exp, log and pow that are the same on every platform.
 *
 * Ports of fdlibm's e_exp.c and e_log.c (Sun Microsystems, 1993; the
 * algorithms and constants are theirs). They use only + - * /, comparisons
 * and bit operations on the 64-bit pattern (through Int64, which
 * js_of_ocaml emulates exactly), so native code and the browser get the same
 * bits, where libm and JavaScript's Math do not. Error < 1 ulp. */

let high = (x: float): int =>
  /* the high 32 bits as a signed 32-bit int, as fdlibm's __HI (in Int32's
     range, so the same under js_of_ocaml's 32-bit ints) */
  Int32.to_int(Int64.to_int32(Int64.shift_right(Int64.bits_of_float(x), 32)));

let low_is_zero = (x: float): bool => Int64.equal(Int64.logand(Int64.bits_of_float(x), 0xFFFFFFFFL), 0L);

let with_high = (x: float, h: int): float =>
  Int64.float_of_bits(
    Int64.logor(
      Int64.shift_left(Int64.of_int32(Int32.of_int(h)), 32),
      Int64.logand(Int64.bits_of_float(x), 0xFFFFFFFFL),
    ),
  );

/* x * 2^k by adding to the exponent (x normal, the result normal), else in
   two exact steps */
let scale = (x: float, k: int): float =>
  if (k >= -1021 && k <= 1023) {
    with_high(x, high(x) + k lsl 20);
  } else if (k < -1021) {
    with_high(x, high(x) + (k + 1000) lsl 20) *. 9.33263618503218878990e-302 /* 2^-1000 */;
  } else {
    with_high(x, high(x) + (k - 1) lsl 20) *. 2.0;
  };

let exp = (x0: float): float => {
  let ln2hi = [|6.93147180369123816490e-01, (-6.93147180369123816490e-01)|];
  let ln2lo = [|1.90821492927058770002e-10, (-1.90821492927058770002e-10)|];
  let halF = [|0.5, (-0.5)|];
  let invln2 = 1.44269504088896338700e+00;
  let p1 = 1.66666666666666019037e-01
  and p2 = (-2.77777777770155933842e-03)
  and p3 = 6.61375632143793436117e-05
  and p4 = (-1.65339022054652515390e-06)
  and p5 = 4.13813679705723846039e-08;
  let hx0 = high(x0);
  let xsb = hx0 < 0 ? 1 : 0;
  let hx = hx0 land 0x7fffffff;
  if (Float.is_nan(x0)) {
    x0;
  } else if (hx >= 0x40862E42 && x0 > 7.09782712893383973096e+02) {
    Float.infinity;
  } else if (hx >= 0x40862E42 && x0 < (-7.45133219101941108420e+02)) {
    0.0;
  } else if (x0 == Float.infinity) {
    x0;
  } else if (x0 == Float.neg_infinity) {
    0.0;
  } else if (hx < 0x3e300000) {
    /* |x| < 2^-28 */
    1.0 +. x0;
  } else {
    let (x, hi, lo, k) =
      if (hx > 0x3fd62e42) {
        /* |x| > 0.5 ln2 */
        if (hx < 0x3FF0A2B2) {
          /* |x| < 1.5 ln2 */
          let hi = x0 -. ln2hi[xsb];
          let lo = ln2lo[xsb];
          (hi -. lo, hi, lo, 1 - xsb - xsb);
        } else {
          let k = Float.to_int(Float.trunc(invln2 *. x0 +. halF[xsb]));
          let t = float_of_int(k);
          let hi = x0 -. t *. ln2hi[0];
          let lo = t *. ln2lo[0];
          (hi -. lo, hi, lo, k);
        };
      } else {
        (x0, 0.0, 0.0, 0);
      };
    let t = x *. x;
    let c = x -. t *. (p1 +. t *. (p2 +. t *. (p3 +. t *. (p4 +. t *. p5))));
    if (k == 0) {
      1.0 -. (x *. c /. (c -. 2.0) -. x);
    } else {
      let y = 1.0 -. (lo -. x *. c /. (2.0 -. c) -. hi);
      scale(y, k);
    };
  };
};

let log = (x0: float): float => {
  let ln2_hi = 6.93147180369123816490e-01
  and ln2_lo = 1.90821492927058770002e-10
  and two54 = 1.80143985094819840000e+16;
  let lg1 = 6.666666666666735130e-01
  and lg2 = 3.999999999940941908e-01
  and lg3 = 2.857142874366239149e-01
  and lg4 = 2.222219843214978396e-01
  and lg5 = 1.818357216161805012e-01
  and lg6 = 1.531383769920937332e-01
  and lg7 = 1.479819860511658591e-01;
  let hx = high(x0);
  if (hx < 0x00100000 && hx land 0x7fffffff == 0 && low_is_zero(x0)) {
    Float.neg_infinity;
  } else if (hx < 0) {
    Float.nan;
  } else {
    let (x, hx, k) = hx < 0x00100000 ? {
                                         let x = x0 *. two54;
                                         (x, high(x), (-54));
                                       } : (x0, hx, 0);
    if (hx >= 0x7ff00000) {
      x +. x;
    } else {
      let k = k + (hx asr 20) - 1023;
      let hx = hx land 0x000fffff;
      let i = (hx + 0x95f64) land 0x100000;
      let x = with_high(x, hx lor (i lxor 0x3ff00000));
      let k = k + (i asr 20);
      let f = x -. 1.0;
      let dk = float_of_int(k);
      if (0x000fffff land (2 + hx) < 3) {
        if (f == 0.0) {
          k == 0 ? 0.0 : dk *. ln2_hi +. dk *. ln2_lo;
        } else {
          let r = f *. f *. (0.5 -. 0.33333333333333333 *. f);
          k == 0 ? f -. r : dk *. ln2_hi -. (r -. dk *. ln2_lo -. f);
        };
      } else {
        let s = f /. (2.0 +. f);
        let z = s *. s;
        let i = hx - 0x6147a;
        let w = z *. z;
        let j = 0x6b851 - hx;
        let t1 = w *. (lg2 +. w *. (lg4 +. w *. lg6));
        let t2 = z *. (lg1 +. w *. (lg3 +. w *. (lg5 +. w *. lg7)));
        let r = t2 +. t1;
        if (i lor j > 0) {
          let hfsq = 0.5 *. f *. f;
          k == 0 ? f -. (hfsq -. s *. (hfsq +. r)) : dk *. ln2_hi -. (hfsq -. (s *. (hfsq +. r) +. dk *. ln2_lo) -. f);
        } else {
          k == 0 ? f -. s *. (f -. r) : dk *. ln2_hi -. (s *. (f -. r) -. dk *. ln2_lo -. f);
        };
      };
    };
  };
};

/* x^y: an integer exponent up to 2^31 by repeated squaring (exact where the
   powers are), otherwise exp (y log x); a negative base needs an integer
   exponent (else nan) */
let pow = (x: float, y: float): float => {
  let rec ipow = (b, n) =>
    if (n == 0) {
      1.0;
    } else {
      let h = ipow(b *. b, n / 2);
      n mod 2 == 1 ? h *. b : h;
    };
  if (Float.is_nan(x) || Float.is_nan(y)) {
    y == 0.0 ? 1.0 : Float.nan;
  } else if (Float.is_integer(y) && Float.abs(y) <= 2147483647.0) {
    let n = Float.to_int(y);
    n >= 0 ? ipow(x, n) : 1.0 /. ipow(x, - n);
  } else if (x < 0.0) {
    Float.nan;
  } else if (x == 0.0) {
    y > 0.0 ? 0.0 : Float.infinity;
  } else {
    exp(y *. log(x));
  };
};

/* x with d digits after the point, rounded to nearest (an exact tie to
   even natively; under js_of_ocaml an exact tie may round up) */
let show_fixed = (d: int, x: float): string =>
  if (Float.is_nan(x)) {
    "nan";
  } else if (Float.is_integer(x) || Float.abs(x) < Float.infinity) {
    Printf.sprintf("%.*f", max(0, min(d, 30)), x);
  } else {
    x > 0.0 ? "inf" : "-inf";
  };
