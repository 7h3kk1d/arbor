/* p38: data files as terms.
 *
 * A checkout's `name.csv` is the term `name : Text` whose value is the
 * file's bytes. Its text (the text-level object) is the bytes after a
 * header no source file can start with (a NUL byte), so it is
 * content-addressed, merges and travels like any term, and is written back
 * as `name.csv`. Parsing does not lex it: the CST is one text token holding
 * the whole text (printing gives it back), and desugaring takes the bytes as
 * they are. */

let header = "\000data csv\n";
let ext = ".csv";

let is_data = (s: string): bool =>
  String.length(s) >= String.length(header) && String.sub(s, 0, String.length(header)) == header;

let of_file = (bytes: string): string => header ++ bytes;

let bytes = (s: string): string => {
  let h = String.length(header);
  String.sub(s, h, String.length(s) - h);
};
