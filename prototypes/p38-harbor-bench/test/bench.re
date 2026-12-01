/* p38: what the benchmark needs from the language: data terms, exp/log/pow,
   fixed decimals, native splitting */

open P38_substrate;

let check_str = (msg, a, b) => Alcotest.(check(string))(msg, a, b);
let check_bool = (msg, a, b) => Alcotest.(check(bool))(msg, a, b);

/* the values of a draft's terms, by name */
let values = (items: list((string, string))): (string => string) => {
  let st = Store.create();
  let w = Working.create(st, ~id="t", ~name="t");
  let wt = Working.commit(st, {...w, draft: List.map(((n, s)) => (n, Working.Text(s)), items)}, "");
  p =>
    switch (Option.bind(Translate.term_at(st, Translate.at(st, Store.L_value, wt.head), [p]), Store.get(st))) {
    | Some(Store.Value(v)) => Value.show(v)
    | Some(o) => Store.show_obj(o)
    | None => "<none>"
    };
};

/* one ulp apart at most */
let near = (a, b) =>
  Flt.same(a, b)
  || Float.abs(a -. b) <= Float.abs(Float.succ(b) -. b) +. 0.0;

let test_exp_log = () => {
  check_bool("exp 0 = 1", true, Flt.exp(0.0) == 1.0);
  check_bool("log 1 = 0", true, Flt.log(1.0) == 0.0);
  check_bool("exp 1 = e, within an ulp (fdlibm, as Java StrictMath)", true, near(Flt.exp(1.0), 2.718281828459045));
  check_bool("log 2 = ln 2", true, Flt.log(2.0) == 0.6931471805599453);
  check_bool("log 0 = -inf, log -1 = nan", true, Flt.log(0.0) == Float.neg_infinity && Float.is_nan(Flt.log(-1.0)));
  check_bool("exp overflows to inf and underflows to 0", true, Flt.exp(1000.0) == Float.infinity && Flt.exp(-1000.0) == 0.0);
  /* within an ulp of the platform's libm over a sweep of magnitudes */
  let bad = ref([]);
  for (i in -400 to 400) {
    let x = float_of_int(i) *. 0.173;
    if (!near(Flt.exp(x), Stdlib.exp(x))) {
      bad := [Printf.sprintf("exp %g: %h vs %h", x, Flt.exp(x), Stdlib.exp(x)), ...bad^];
    };
    let y = Stdlib.exp(float_of_int(i) *. 0.11);
    if (!near(Flt.log(y), Stdlib.log(y))) {
      bad := [Printf.sprintf("log %g: %h vs %h", y, Flt.log(y), Stdlib.log(y)), ...bad^];
    };
  };
  check_str("within an ulp of libm", "", String.concat("; ", bad^));
  check_bool("subnormal log", true, near(Flt.log(5e-320), Stdlib.log(5e-320)));
  check_bool("pow: integer exponents exactly", true, Flt.pow(2.0, 10.0) == 1024.0 && Flt.pow(-2.0, 3.0) == -8.0 && Flt.pow(4.0, -1.0) == 0.25);
  check_bool("pow: a fraction", true, Float.abs(Flt.pow(2.0, 0.5) -. Stdlib.sqrt(2.0)) < 1e-15);
  check_bool("pow: a negative base with a fraction is nan", true, Float.is_nan(Flt.pow(-2.0, 0.5)));
};

let test_builtins = () => {
  let v =
    values([
      ("e", "#exp 1.0"),
      ("fixed", "#showFixed 2 34.6542"),
      ("fixed0", "#showFixed 0 2.5"),
      ("fixedBig", "#showFixed 3 12345678901.23456"),
      ("pieces", "#split \",\" \"a,,b\""),
      ("sepEmpty", "#split \"\" \"a\""),
      ("ls", "#lines \"x,y\\r\\n1,2\\r\\n\""),
      ("p", "#pow 10.0 3.0"),
      ("a", "#absF (0.0 -. 2.5)"),
      ("n", "#isNaN (#log (0.0 -. 1.0))"),
    ]);
  check_str("#exp", "2.7182818284590455", v("e"));
  check_str("#showFixed 2", "\"34.65\"", v("fixed"));
  check_str("#showFixed: an exact tie to even", "\"2\"", v("fixed0"));
  check_str("#showFixed: past 32 bits", "\"12345678901.235\"", v("fixedBig"));
  check_str("#split keeps empty pieces", "[\"a\", \"\", \"b\"]", v("pieces"));
  check_bool("#split on an empty separator is undetermined", true, String.starts_with(~prefix="?(", v("sepEmpty")));
  check_str("#lines drops \\r and the empty last line", "[\"x,y\", \"1,2\"]", v("ls"));
  check_str("#pow", "1000.0", v("p"));
  check_str("#absF", "2.5", v("a"));
  check_str("#isNaN", "true", v("n"));
};

let counter = ref(0);
let tmp = name => {
  incr(counter);
  let d = Filename.concat(Filename.get_temp_dir_name(), Printf.sprintf("p38-%s-%d-%d", name, Random.int(1_000_000), counter^));
  Disk.mkdirs(d);
  d;
};

/* a .csv file is a Text term; it round-trips through the files */
let test_data_terms = () => {
  let p = Remote.party("d");
  let wt = Working.create(p.st, ~id="d", ~name="d");
  let root = tmp("data");
  Disk.mkdirs(Filename.concat(root, "data"));
  let csv = "name,fare\r\n\"Doe, Jane\",7.25\r\nBo,\"71.2833\"\r\n";
  Disk.write_file(Filename.concat(root, "data/t.csv"), csv);
  Disk.write_file(Filename.concat(root, "rows.p38"), "case #lines data/t of { [] -> \"\" | a :: r -> case r of { [] -> \"\" | b :: r2 -> case r2 of { [] -> \"\" | c :: z -> c } } }");
  let hd = Change.redraft(p, wt, ~base=wt.base, ~head=wt.head);
  let fd = Checkout.read(root, ~head=hd);
  let wt1 = Change.autowire(p, Change.edit(p, {...wt, draft: hd}, _ => fd));
  let value = path =>
    switch (Option.bind(Translate.term_at(p.st, Translate.at(p.st, Store.L_value, wt1.head), String.split_on_char('/', path)), Store.get(p.st))) {
    | Some(Store.Value(v)) => v
    | Some(o) => Value.Indet(Store.show_obj(o))
    | None => Value.Indet("none")
    };
  check_bool("the term's value is the file's bytes", true, value("data/t") == Value.Text(csv));
  check_str("a term reads it", "\"Bo,\\\"71.2833\\\"\"", Value.show(value("rows")));
  let back = tmp("data-back");
  Checkout.write(back, Change.redraft(p, wt1, ~base=wt1.base, ~head=wt1.head));
  check_str("written back as data/t.csv, byte for byte", csv, Disk.read_file(Filename.concat(back, "data/t.csv")));
  check_bool("and no data/t.p38", false, Sys.file_exists(Filename.concat(back, "data/t.p38")));
};

/* a 2 MB table: split into rows and fields and summed, in the default fuel */
let test_big_table = () => {
  let b = Buffer.create(2_200_000);
  Buffer.add_string(b, "id,x,y\n");
  for (i in 1 to 60_000) {
    Buffer.add_string(b, Printf.sprintf("%d,%d.25,row number %d with some padding text\n", i, i mod 100, i));
  };
  let csv = Buffer.contents(b);
  check_bool("over 2 MB", true, String.length(csv) > 2_000_000);
  let sum = "let rec go : [Text] -> Float -> Float = \\rows: [Text]. \\acc: Float. case rows of { [] -> acc | r :: rest -> case #split \",\" r of { [] -> go rest acc | a :: fs -> case fs of { [] -> go rest acc | x :: z -> go rest (acc +. (#parseFloat x).value) } } } in go (#lines data) 0.0";
  let v = values([("data", Datafile.of_file(csv)), ("sum", sum)]);
  /* sum of (i mod 100) + 0.25 over 60000 rows, plus the header's 0 */
  let expect = ref(0.0);
  for (i in 1 to 60_000) {
    expect := expect^ +. float_of_int(i mod 100) +. 0.25;
  };
  check_str("summed", Flt.show(expect^), v("sum"));
};

let suites = [
  (
    "p38 benchmark language",
    [
      Alcotest.test_case("exp, log and pow from fdlibm", `Quick, test_exp_log),
      Alcotest.test_case("the new built-ins", `Quick, test_builtins),
      Alcotest.test_case("a .csv file is a Text term", `Quick, test_data_terms),
      Alcotest.test_case("a 2 MB table in the default fuel", `Quick, test_big_table),
    ],
  ),
];
