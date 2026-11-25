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
