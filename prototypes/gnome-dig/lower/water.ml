(* gnome-dig: Gnome world's water, lowered by hand into the IR (wasm.ml) as a
   compiler would lower world/arbor/*.p37: the same functions (each arbor
   term or inner let rec is one function here), the same persistent chunked
   arrays and batched writes, the same order of everything. What a compiler
   adds over the VM, and what is done here by hand:

   - Int and Float unboxed (i32, f64; Floats stored as f32, as #floatsSetMany does);
   - records that are only taken apart become several values: the scan's
     carried {c, x, dirty} tiles are three parameters each, {wat, wake} and
     {ws, wake} are two results;
   - closures over constants become one environment struct (`env`);
   - every loop is a tail call (return_call);
   - / and % are arbor's (rounding down: fdiv, fmod).

   Not done: anything a compiler could not justify from the arbor program
   (no in-place update, no fusing of a row's writes into the pass). The write
   lists are real lists of structs, reversed and applied per row as in the
   arbor code.

     dune exec lower/water.exe -- OUT.wasm      then world/water-wasm.mjs runs it *)
open P37_substrate.Wasm

let ww = 896 and wh = 208 and wbc = 112
let eps = 0.001

(* types *)
let t_cf = 0 and t_ci = 1 and t_sf = 2 and t_si = 3 and t_floats = 4 and t_ints = 5 and t_wf = 6 and t_wi = 7 and t_env = 8
let types =
  [ Array (V F32, true); Array (V I32, true);
    Array (V (Ref (false, t_cf)), true); Array (V (Ref (false, t_ci)), true);
    Struct [ (V I32, false); (V (Ref (false, t_sf)), false) ];
    Struct [ (V I32, false); (V (Ref (false, t_si)), false) ];
    Struct [ (V I32, false); (V F32, false); (V (Ref (true, t_wf)), false) ];
    Struct [ (V I32, false); (V I32, false); (V (Ref (true, t_wi)), false) ];
    (* env: mat root pores flow cling from fr wt sw *)
    Struct [ (V (Ref (false, t_ints)), false); (V (Ref (false, t_ints)), false);
             (V (Ref (false, t_floats)), false); (V (Ref (false, t_floats)), false); (V (Ref (false, t_floats)), false);
             (V I32, false); (V I32, false); (V I32, false); (V I32, false) ] ]
let rF = Ref (false, t_floats) and rI = Ref (false, t_ints) and rWF = Ref (true, t_wf) and rWI = Ref (true, t_wi) and rE = Ref (false, t_env)

let i n = I32c n and f x = F64c x and g n = Get n
let env k = struct_get t_env k (g "e")
let mat = env 0 and root = env 1 and pores = env 2 and flow = env 3 and cling = env 4
let from_ = env 5 and fr = env 6 and wt = env 7 and sw = env 8
let fdiv a b = Call ("fdiv", [ a; b ]) and fmod a b = Call ("fmod", [ a; b ])
let fget a ix = Call ("fget", [ a; ix ]) and iget a ix = Call ("iget", [ a; ix ])
let min_ a b = If ([ F64 ], f64_lt a b, a, b)
let fn ?(export = false) name params results body = { name; params; results; body; export }

(* ---- arbor's Int division, rounding down ---- *)
let fdiv_f = fn "fdiv" [ ("a", I32); ("b", I32) ] [ I32 ]
    (Let ("q", I32, i32_div (g "a") (g "b"),
          If ([ I32 ], and_ (i32_ne (i32_rem (g "a") (g "b")) (i 0)) (i32_ne (i32_lt (g "a") (i 0)) (i32_lt (g "b") (i 0))),
              i32_sub (g "q") (i 1), g "q")))
let fmod_f = fn "fmod" [ ("a", I32); ("b", I32) ] [ I32 ] (i32_sub (g "a") (i32_mul (g "b") (fdiv (g "a") (g "b"))))

(* ---- persistent arrays (src/parr.re): chunks of 1024 ---- *)
let fget_f = fn ~export:true "fget" [ ("a", rF); ("i", I32) ] [ F64 ]
    (f64_promote (array_get t_cf (array_get t_sf (struct_get t_floats 1 (g "a")) (i32_shr (g "i") (i 10))) (i32_and (g "i") (i 1023))))
let iget_f = fn ~export:true "iget" [ ("a", rI); ("i", I32) ] [ I32 ]
    (array_get t_ci (array_get t_si (struct_get t_ints 1 (g "a")) (i32_shr (g "i") (i 10))) (i32_and (g "i") (i 1023)))
(* making arrays (the harness loads the world into fresh ones before any step) *)
let mk name t_c t_s t_arr =
  [ fn ("fill_" ^ name) [ ("s", Ref (false, t_s)); ("j", I32); ("k", I32); ("n", I32) ] []
      (If ([], i32_ge (g "j") (g "k"), Nop,
           Seq [ array_set t_s (g "s") (g "j")
                   (array_new_default t_c (If ([ I32 ], i32_lt (i32_sub (g "n") (i32_mul (g "j") (i 1024))) (i 1024),
                                               i32_sub (g "n") (i32_mul (g "j") (i 1024)), i 1024)));
                 RCall ("fill_" ^ name, [ g "s"; i32_add (g "j") (i 1); g "k"; g "n" ]) ]));
    fn ~export:true (name ^ "make") [ ("n", I32) ] [ Ref (false, t_arr) ]
      (Let ("k", I32, i32_div (i32_add (g "n") (i 1023)) (i 1024),
       Let ("s", Ref (false, t_s), array_new t_s (array_new_default t_c (i 0)) (g "k"),
            Seq [ Call ("fill_" ^ name, [ g "s"; i 0; g "k"; g "n" ]); struct_new t_arr [ g "n"; g "s" ] ]))) ]
let fpoke_f = fn ~export:true "fpoke" [ ("a", rF); ("i", I32); ("x", F64) ] []
    (array_set t_cf (array_get t_sf (struct_get t_floats 1 (g "a")) (i32_shr (g "i") (i 10))) (i32_and (g "i") (i 1023)) (f32_demote (g "x")))
let ipoke_f = fn ~export:true "ipoke" [ ("a", rI); ("i", I32); ("x", I32) ] []
    (array_set t_ci (array_get t_si (struct_get t_ints 1 (g "a")) (i32_shr (g "i") (i 10))) (i32_and (g "i") (i 1023)) (g "x"))
(* set_many: copy the spine once, each touched chunk once, then write in order *)
let setmany name t_c t_s t_arr t_w vt_w =
  let r_s = Ref (false, t_s) in
  [ fn ("sm_go_" ^ name) [ ("ns", r_s); ("fresh", Ref (false, t_ci)); ("ws", vt_w) ] []
      (If ([], ref_is_null (g "ws"), Nop,
           Let ("w", Ref (false, t_w), ref_as_non_null (g "ws"),
           Let ("ix", I32, struct_get t_w 0 (g "w"),
           Let ("j", I32, i32_shr (g "ix") (i 10),
           Seq [ When (i32_eqz (array_get t_ci (g "fresh") (g "j")),
                       Let ("old", Ref (false, t_c), array_get t_s (g "ns") (g "j"),
                       Let ("len", I32, array_len (g "old"),
                       Let ("nc", Ref (false, t_c), array_new_default t_c (g "len"),
                            Seq [ array_copy t_c t_c (g "nc") (i 0) (g "old") (i 0) (g "len");
                                  array_set t_s (g "ns") (g "j") (g "nc");
                                  array_set t_ci (g "fresh") (g "j") (i 1) ]))));
                 array_set t_c (array_get t_s (g "ns") (g "j")) (i32_and (g "ix") (i 1023)) (struct_get t_w 1 (g "w"));
                 RCall ("sm_go_" ^ name, [ g "ns"; g "fresh"; struct_get t_w 2 (g "w") ]) ])))));
    fn (name ^ "setmany") [ ("a", Ref (false, t_arr)); ("ws", vt_w) ] [ Ref (false, t_arr) ]
      (If ([ Ref (false, t_arr) ], ref_is_null (g "ws"), g "a",
           Let ("s", r_s, struct_get t_arr 1 (g "a"),
           Let ("n", I32, array_len (g "s"),
           Let ("ns", r_s, array_new t_s (array_get t_s (g "s") (i 0)) (g "n"),
           Let ("fresh", Ref (false, t_ci), array_new_default t_ci (g "n"),
                Seq [ array_copy t_s t_s (g "ns") (i 0) (g "s") (i 0) (g "n");
                      Call ("sm_go_" ^ name, [ g "ns"; g "fresh"; g "ws" ]);
                      struct_new t_arr [ struct_get t_arr 0 (g "a"); g "ns" ] ])))))) ]
(* a row's writes, oldest first *)
let revf = fn "revf" [ ("l", rWF); ("acc", rWF) ] [ rWF ]
    (If ([ rWF ], ref_is_null (g "l"), g "acc",
         Let ("w", Ref (false, t_wf), ref_as_non_null (g "l"),
              RCall ("revf", [ struct_get t_wf 2 (g "w"); struct_new t_wf [ struct_get t_wf 0 (g "w"); struct_get t_wf 1 (g "w"); g "acc" ] ]))))

(* ---- wakeNear.p37 ---- *)
let wake_near = fn "wakeNear" [ ("wake", rI); ("c", I32); ("r", I32); ("t", I32) ] [ rI ]
    (If ([ rI ], or_ (or_ (i32_lt (g "c") (i 0)) (i32_ge (g "c") (i ww))) (or_ (i32_lt (g "r") (i 0)) (i32_ge (g "r") (i wh))), g "wake",
     Let ("k", I32, i32_add (i32_mul (fdiv (g "r") (i 8)) (i wbc)) (fdiv (g "c") (i 8)),
     Let ("cm", I32, fmod (g "c") (i 8), Let ("rm", I32, fmod (g "r") (i 8),
     (* the targets: this block, across, down (-1: none) *)
     Let ("ta", I32, If ([ I32 ], i32_eq (g "cm") (i 0), If ([ I32 ], i32_gt (g "c") (i 0), i32_sub (g "k") (i 1), i (-1)),
                         If ([ I32 ], and_ (i32_eq (g "cm") (i 7)) (i32_lt (i32_add (g "c") (i 1)) (i ww)), i32_add (g "k") (i 1), i (-1))),
     Let ("td", I32, If ([ I32 ], i32_eq (g "rm") (i 0), If ([ I32 ], i32_gt (g "r") (i 0), i32_sub (g "k") (i wbc), i (-1)),
                         If ([ I32 ], and_ (i32_eq (g "rm") (i 7)) (i32_lt (i32_add (g "r") (i 1)) (i wh)), i32_add (g "k") (i wbc), i (-1))),
     let push tgt lst = If ([ rWI ], and_ (i32_ge tgt (i 0)) (i32_ne (iget (g "wake") tgt) (g "t")), struct_new t_wi [ tgt; g "t"; lst ], lst) in
     Let ("l", rWI, push (g "k") (push (g "ta") (push (g "td") (RefNull t_wi))),
          If ([ rI ], ref_is_null (g "l"), g "wake", Call ("isetmany", [ g "wake"; g "l" ]))))))))))

(* ---- down.p37 ---- *)
let down_cells =
  let p = [ ("e", rE); ("r", I32); ("base", I32); ("edge", I32); ("wat", rF); ("c", I32); ("cend", I32); ("ws", rWF); ("wake", rI) ] in
  let next = RCall ("down_cells", [ g "e"; g "r"; g "base"; g "edge"; g "wat"; i32_add (g "c") (i 1); g "cend"; g "ws"; g "wake" ]) in
  let res = [ rWF; rI ] in
  fn "down_cells" p res
    (If (res, i32_ge (g "c") (g "cend"), Multi [ g "ws"; g "wake" ],
     Let ("a", I32, i32_add (g "base") (g "c"), Let ("wa", F64, fget (g "wat") (g "a"),
     If (res, f64_le (g "wa") (f 0.0005), next,
     Let ("ma", I32, iget mat (g "a"), Let ("pa", F64, fget pores (g "ma"),
     If (res, f64_eq (g "pa") (f 0.), next,
     Let ("b", I32, i32_add (g "a") (i ww), Let ("mb", I32, iget mat (g "b"), Let ("pb", F64, fget pores (g "mb"),
     If (res, f64_eq (g "pb") (f 0.), next,
     Let ("free", F64, f64_mul (f64_sub (g "wa") (fget cling (g "ma"))) (g "pa"),
     If (res, f64_le (g "free") (f 0.), next,
     Let ("wb", F64, fget (g "wat") (g "b"),
     Let ("room", F64, f64_mul (f64_sub (f 1.) (g "wb")) (g "pb"),
     If (res, f64_le (g "room") (f 0.0001), next,
     Let ("fa", F64, fget flow (g "ma"), Let ("fb", F64, fget flow (g "mb"), Let ("ra", I32, iget root (g "a"),
     Let ("kk", F64, f64_mul (min_ (g "fa") (g "fb")) (If ([ F64 ], i32_eqz (g "ra"), f 1., f64_add (f 1.) (f64_mul (f64_of_i32 (g "ra")) (f 1.5)))),
     Let ("k", F64, min_ (g "kk") (f 1.),
     Let ("fk", F64, f64_mul (g "free") (g "k"),
     Let ("qv", F64, min_ (g "fk") (g "room"),
     Let ("ws2", rWF, struct_new t_wf [ g "a"; f32_demote (f64_sub (g "wa") (f64_div (g "qv") (g "pa")));
                                         struct_new t_wf [ g "b"; f32_demote (f64_add (g "wb") (f64_div (g "qv") (g "pb"))); g "ws" ] ],
     Let ("wake2", rI, If ([ rI ], f64_gt (g "qv") (f eps),
                           Let ("w1", rI, Call ("wakeNear", [ g "wake"; g "c"; g "r"; wt ]),
                                If ([ rI ], g "edge", Call ("wakeNear", [ g "w1"; g "c"; i32_add (g "r") (i 1); wt ]), g "w1")),
                           g "wake"),
          RCall ("down_cells", [ g "e"; g "r"; g "base"; g "edge"; g "wat"; i32_add (g "c") (i 1); g "cend"; g "ws2"; g "wake2" ])))))))))))))))))))))))))))
let down_blocks =
  let res = [ rWF; rI ] in
  let next ws wake = RCall ("down_blocks", [ g "e"; g "r"; g "base"; g "rb"; g "edge"; g "wat"; i32_add (g "bc") (i 1); ws; wake ]) in
  fn "down_blocks" [ ("e", rE); ("r", I32); ("base", I32); ("rb", I32); ("edge", I32); ("wat", rF); ("bc", I32); ("ws", rWF); ("wake", rI) ] res
    (If (res, i32_ge (g "bc") (i wbc), Multi [ g "ws"; g "wake" ],
     If (res, i32_lt (iget (g "wake") (i32_add (g "rb") (g "bc"))) fr, next (g "ws") (g "wake"),
     Let ("c0", I32, i32_mul (g "bc") (i 8),
     LetM ([ ("ws2", rWF); ("wake2", rI) ],
           Call ("down_cells", [ g "e"; g "r"; g "base"; g "edge"; g "wat"; g "c0";
                                 If ([ I32 ], i32_lt (i32_add (g "c0") (i 8)) (i ww), i32_add (g "c0") (i 8), i ww); g "ws"; g "wake" ]),
           next (g "ws2") (g "wake2"))))))
let down_rows =
  let res = [ rF; rI ] in
  fn "down_rows" [ ("e", rE); ("r", I32); ("wat", rF); ("wake", rI) ] res
    (If (res, i32_lt (g "r") from_, Multi [ g "wat"; g "wake" ],
     Let ("base", I32, i32_mul (g "r") (i ww),
     LetM ([ ("ws", rWF); ("wake2", rI) ],
           Call ("down_blocks", [ g "e"; g "r"; g "base"; i32_mul (fdiv (g "r") (i 8)) (i wbc); i32_eq (fmod (g "r") (i 8)) (i 7);
                                  g "wat"; i 0; RefNull t_wf; g "wake" ]),
           RCall ("down_rows", [ g "e"; i32_sub (g "r") (i 1); Call ("fsetmany", [ g "wat"; Call ("revf", [ g "ws"; RefNull t_wf ]) ]); g "wake2" ])))))

(* ---- across.p37 ---- *)
(* give: one side; this tile (t) and the one at c2 (n), what each is after *)
let give =
  let res = [ I32; F64; I32; I32; F64; I32; rI ] in
  let same = Multi [ g "tc"; g "tx"; g "td"; g "nc"; g "nx"; g "nd"; g "wake" ] in
  fn "give" [ ("e", rE); ("r", I32); ("c", I32); ("base", I32); ("ma", I32); ("pa", F64); ("fa", F64); ("two", F64);
              ("tc", I32); ("tx", F64); ("td", I32); ("nc", I32); ("nx", F64); ("nd", I32); ("wake", rI) ] res
    (Let ("mn", I32, iget mat (i32_add (g "base") (g "nc")), Let ("pn", F64, fget pores (g "mn"),
     If (res, f64_eq (g "pn") (f 0.), same,
     If (res, f64_ge (g "nx") (f64_sub (g "tx") (f 0.01)), same,
     If (res, and_ (and_ (i32_eqz (g "mn")) (i32_ne (g "ma") (i 0))) (f64_lt (g "tx") (f 0.9)), same,
     Let ("fn_", F64, fget flow (g "mn"),
     Let ("kk", F64, f64_mul (f64_mul (min_ (g "fa") (g "fn_")) (f 0.5)) (g "two"),
     Let ("k", F64, min_ (g "kk") (f 1.),
     Let ("qv", F64, f64_mul (f64_mul (f64_mul (f64_sub (g "tx") (g "nx")) (min_ (g "pa") (g "pn"))) (f 0.5)) (g "k"),
          Multi [ g "tc"; f32_round (f64_sub (g "tx") (f64_div (g "qv") (g "pa"))); i 1;
                  g "nc"; f32_round (f64_add (g "nx") (f64_div (g "qv") (g "pn"))); i 1;
                  If ([ rI ], f64_gt (g "qv") (f eps), Call ("wakeNear", [ g "wake"; g "c"; g "r"; wt ]), g "wake") ]))))))))))
let scan =
  let res = [ rWF; rI ] in
  let emit tc tx td ws = If ([ rWF ], td, struct_new t_wf [ i32_add (g "base") tc; f32_demote tx; ws ], ws) in
  let inside c = and_ (i32_ge c (i 0)) (i32_lt c (i ww)) in
  let scan_args p on (bc, bx, bd) (ac, ax, ad) ws wake = [ g "e"; g "r"; g "base"; g "rb"; g "wat"; p; on; bc; bx; bd; ac; ax; ad; ws; wake ] in
  fn "scan" [ ("e", rE); ("r", I32); ("base", I32); ("rb", I32); ("wat", rF); ("p", I32); ("on", I32);
              ("bc", I32); ("bx", F64); ("bd", I32); ("ac", I32); ("ax", F64); ("ad", I32); ("ws", rWF); ("wake", rI) ] res
    (If (res, i32_ge (g "p") (i ww), Multi [ emit (g "bc") (g "bx") (g "bd") (emit (g "ac") (g "ax") (g "ad") (g "ws")); g "wake" ],
     Let ("c", I32, If ([ I32 ], i32_gt sw (i 0), g "p", i32_sub (i (ww - 1)) (g "p")),
     Let ("on2", I32, If ([ I32 ], or_ (i32_eq (fmod (g "c") (i 8)) (If ([ I32 ], i32_gt sw (i 0), i 0, i 7))) (i32_eqz (g "p")),
                          i32_ge (iget (g "wake") (i32_add (g "rb") (fdiv (g "c") (i 8)))) fr, g "on"),
     Let ("wc", F64, If ([ F64 ], i32_eq (g "ac") (g "c"), g "ax", fget (g "wat") (i32_add (g "base") (g "c"))),
     Let ("cd", I32, and_ (i32_eq (g "ac") (g "c")) (g "ad"),
     let pass = RCall ("scan", scan_args (i32_add (g "p") (i 1)) (g "on2") (g "c", g "wc", g "cd") (i (-9), f 0., i 0)
                         (emit (g "bc") (g "bx") (g "bd") (g "ws")) (g "wake")) in
     If (res, or_ (i32_eqz (g "on2")) (f64_le (g "wc") (f 0.002)), pass,
     Let ("a", I32, i32_add (g "base") (g "c"), Let ("ma", I32, iget mat (g "a"), Let ("pa", F64, fget pores (g "ma"),
     If (res, f64_eq (g "pa") (f 0.), pass,
     Let ("b", I32, i32_add (g "a") (i ww),
     If (res, and_ (f64_gt (fget pores (iget mat (g "b"))) (f 0.)) (f64_lt (fget (g "wat") (g "b")) (f 0.98)), pass,
     Let ("fa", F64, fget flow (g "ma"), Let ("two", F64, If ([ F64 ], i32_eqz (iget root (g "a")), f 1., f 2.),
     Let ("c2a", I32, i32_add (g "c") sw,
     (* side 0: the tile ahead *)
     LetM ([ ("t0c", I32); ("t0x", F64); ("t0d", I32); ("n0c", I32); ("n0x", F64); ("n0d", I32); ("wk0", rI) ],
           If ([ I32; F64; I32; I32; F64; I32; rI ], inside (g "c2a"),
               Call ("give", [ g "e"; g "r"; g "c"; g "base"; g "ma"; g "pa"; g "fa"; g "two"; g "c"; g "wc"; g "cd";
                               g "c2a"; If ([ F64 ], i32_eq (g "ac") (g "c2a"), g "ax", fget (g "wat") (i32_add (g "base") (g "c2a")));
                               and_ (i32_eq (g "ac") (g "c2a")) (g "ad"); g "wake" ]),
               Multi [ g "c"; g "wc"; g "cd"; i (-9); f 0.; i 0; g "wake" ]),
     Let ("c2b", I32, i32_sub (g "c") sw,
     (* the tile behind, as carried or as it is *)
     Let ("hb", I32, i32_eq (g "bc") (g "c2b"),
     Let ("bhx", F64, If ([ F64 ], g "hb", g "bx", If ([ F64 ], inside (g "c2b"), fget (g "wat") (i32_add (g "base") (g "c2b")), f 0.)),
     Let ("bhd", I32, If ([ I32 ], g "hb", g "bd", i 0),
     (* side 1: the tile behind *)
     LetM ([ ("t1c", I32); ("t1x", F64); ("t1d", I32); ("n1c", I32); ("n1x", F64); ("n1d", I32); ("wk1", rI) ],
           If ([ I32; F64; I32; I32; F64; I32; rI ], inside (g "c2b"),
               Call ("give", [ g "e"; g "r"; g "c"; g "base"; g "ma"; g "pa"; g "fa"; g "two"; g "t0c"; g "t0x"; g "t0d";
                               g "c2b"; g "bhx"; g "bhd"; g "wk0" ]),
               Multi [ g "t0c"; g "t0x"; g "t0d"; g "c2b"; g "bhx"; g "bhd"; g "wk0" ]),
          RCall ("scan", scan_args (i32_add (g "p") (i 1)) (g "on2") (g "t1c", g "t1x", g "t1d")
                   (If ([ I32 ], inside (g "c2a"), g "n0c", i (-9)), If ([ F64 ], inside (g "c2a"), g "n0x", f 0.), If ([ I32 ], inside (g "c2a"), g "n0d", i 0))
                   (If ([ rWF ], inside (g "c2b"), emit (g "n1c") (g "n1x") (g "n1d") (g "ws"), emit (g "bc") (g "bx") (g "bd") (g "ws")))
                   (g "wk1"))))))))))))))))))))))))
let across_rows =
  let res = [ rF; rI ] in
  fn "across_rows" [ ("e", rE); ("r", I32); ("wat", rF); ("wake", rI) ] res
    (If (res, i32_ge (g "r") (i (wh - 1)), Multi [ g "wat"; g "wake" ],
     Let ("base", I32, i32_mul (g "r") (i ww),
     LetM ([ ("ws", rWF); ("wake2", rI) ],
           Call ("scan", [ g "e"; g "r"; g "base"; i32_mul (fdiv (g "r") (i 8)) (i wbc); g "wat"; i 0; i 0;
                           i (-9); f 0.; i 0; i (-9); f 0.; i 0; RefNull t_wf; g "wake" ]),
           RCall ("across_rows", [ g "e"; i32_add (g "r") (i 1); Call ("fsetmany", [ g "wat"; Call ("revf", [ g "ws"; RefNull t_wf ]) ]); g "wake2" ])))))

(* ---- waterStep.p37 (the frame and sweep kept by the caller) ---- *)
let step = fn ~export:true "step"
    [ ("mat", rI); ("root", rI); ("pores", rF); ("flow", rF); ("cling", rF); ("wat", rF); ("wake", rI); ("frame", I32); ("sweep", I32); ("from", I32) ]
    [ rF; rI ]
    (Let ("fr", I32, i32_add (g "frame") (i 1),
     Let ("e", rE, struct_new t_env [ g "mat"; g "root"; g "pores"; g "flow"; g "cling"; g "from"; g "fr"; i32_add (g "fr") (i 90); i32_sub (i 0) (g "sweep") ],
     LetM ([ ("wat1", rF); ("wake1", rI) ], Call ("down_rows", [ g "e"; i (wh - 2); g "wat"; g "wake" ]),
           Call ("across_rows", [ g "e"; g "from"; g "wat1"; g "wake1" ])))))

let funcs =
  [ fdiv_f; fmod_f; fget_f; iget_f ] @ mk "f" t_cf t_sf t_floats @ mk "i" t_ci t_si t_ints @ [ fpoke_f; ipoke_f ]
  @ setmany "f" t_cf t_sf t_floats t_wf rWF @ setmany "i" t_ci t_si t_ints t_wi rWI
  @ [ revf; wake_near; down_cells; down_blocks; down_rows; give; scan; across_rows; step ]

let () =
  let out = if Array.length Sys.argv > 1 then Sys.argv.(1) else "water.wasm" in
  let bytes = emit_module types funcs in
  let oc = open_out_bin out in
  output_string oc bytes; close_out oc;
  Printf.printf "wrote %s (%d bytes, %d functions)\n" out (String.length bytes) (List.length funcs)
