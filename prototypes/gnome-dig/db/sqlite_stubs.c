/* gnome-dig: the few SQLite calls the store needs, against the system's libsqlite3 */
#include <string.h>
#include <sqlite3.h>
#include <caml/mlvalues.h>
#include <caml/memory.h>
#include <caml/alloc.h>
#include <caml/fail.h>
#include <caml/custom.h>

#define Db_val(v) (*((sqlite3 **) Data_custom_val(v)))
#define Stmt_val(v) (*((sqlite3_stmt **) Data_custom_val(v)))

static struct custom_operations db_ops = { "p37.sqlite.db", custom_finalize_default, custom_compare_default,
  custom_hash_default, custom_serialize_default, custom_deserialize_default, custom_compare_ext_default, custom_fixed_length_default };
static struct custom_operations stmt_ops = { "p37.sqlite.stmt", custom_finalize_default, custom_compare_default,
  custom_hash_default, custom_serialize_default, custom_deserialize_default, custom_compare_ext_default, custom_fixed_length_default };

static void fail_db(sqlite3 *db, const char *what) {
  char buf[512];
  snprintf(buf, sizeof buf, "sqlite %s: %s", what, db ? sqlite3_errmsg(db) : "no database");
  caml_failwith(buf);
}

value p37_sqlite_open(value path) {
  CAMLparam1(path);
  CAMLlocal1(r);
  sqlite3 *db = NULL;
  if (sqlite3_open(String_val(path), &db) != SQLITE_OK) { fail_db(db, "open"); }
  sqlite3_busy_timeout(db, 10000);
  r = caml_alloc_custom(&db_ops, sizeof(sqlite3 *), 0, 1);
  Db_val(r) = db;
  CAMLreturn(r);
}

value p37_sqlite_close(value db) {
  CAMLparam1(db);
  if (Db_val(db)) { sqlite3_close_v2(Db_val(db)); Db_val(db) = NULL; }
  CAMLreturn(Val_unit);
}

value p37_sqlite_exec(value db, value sql) {
  CAMLparam2(db, sql);
  char *err = NULL;
  if (sqlite3_exec(Db_val(db), String_val(sql), NULL, NULL, &err) != SQLITE_OK) {
    char buf[512];
    snprintf(buf, sizeof buf, "sqlite exec: %s", err ? err : "?");
    sqlite3_free(err);
    caml_failwith(buf);
  }
  CAMLreturn(Val_unit);
}

value p37_sqlite_prepare(value db, value sql) {
  CAMLparam2(db, sql);
  CAMLlocal1(r);
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(Db_val(db), String_val(sql), caml_string_length(sql), &s, NULL) != SQLITE_OK) fail_db(Db_val(db), "prepare");
  r = caml_alloc_custom(&stmt_ops, sizeof(sqlite3_stmt *), 0, 1);
  Stmt_val(r) = s;
  CAMLreturn(r);
}

value p37_sqlite_finalize(value s) {
  CAMLparam1(s);
  if (Stmt_val(s)) { sqlite3_finalize(Stmt_val(s)); Stmt_val(s) = NULL; }
  CAMLreturn(Val_unit);
}

value p37_sqlite_reset(value s) {
  CAMLparam1(s);
  sqlite3_reset(Stmt_val(s));
  sqlite3_clear_bindings(Stmt_val(s));
  CAMLreturn(Val_unit);
}

/* text and blobs alike: OCaml strings are bytes; copied by SQLite */
value p37_sqlite_bind_blob(value s, value i, value v) {
  CAMLparam3(s, i, v);
  if (sqlite3_bind_blob(Stmt_val(s), Int_val(i), String_val(v), caml_string_length(v), SQLITE_TRANSIENT) != SQLITE_OK)
    fail_db(sqlite3_db_handle(Stmt_val(s)), "bind");
  CAMLreturn(Val_unit);
}

value p37_sqlite_bind_text(value s, value i, value v) {
  CAMLparam3(s, i, v);
  if (sqlite3_bind_text(Stmt_val(s), Int_val(i), String_val(v), caml_string_length(v), SQLITE_TRANSIENT) != SQLITE_OK)
    fail_db(sqlite3_db_handle(Stmt_val(s)), "bind");
  CAMLreturn(Val_unit);
}

/* true: a row is ready; false: done */
value p37_sqlite_step(value s) {
  CAMLparam1(s);
  int rc = sqlite3_step(Stmt_val(s));
  if (rc == SQLITE_ROW) CAMLreturn(Val_true);
  if (rc == SQLITE_DONE) CAMLreturn(Val_false);
  fail_db(sqlite3_db_handle(Stmt_val(s)), "step");
  CAMLreturn(Val_false);
}

value p37_sqlite_column(value s, value i) {
  CAMLparam2(s, i);
  CAMLlocal1(r);
  const void *p = sqlite3_column_blob(Stmt_val(s), Int_val(i));
  int n = sqlite3_column_bytes(Stmt_val(s), Int_val(i));
  r = caml_alloc_string(n);
  if (n > 0) memcpy((char *) Bytes_val(r), p, n);
  CAMLreturn(r);
}

/* zlib, for the cache's larger objects (a world's arrays compress five-fold) */
#include <zlib.h>
#include <stdlib.h>

value p37_zcompress(value src) {
  CAMLparam1(src);
  CAMLlocal1(r);
  uLong n = caml_string_length(src);
  uLongf m = compressBound(n);
  Bytef *buf = malloc(m);
  if (!buf) caml_failwith("zcompress: out of memory");
  if (compress2(buf, &m, (const Bytef *) String_val(src), n, 1) != Z_OK) { free(buf); caml_failwith("zcompress"); }
  r = caml_alloc_string(m);
  memcpy((char *) Bytes_val(r), buf, m);
  free(buf);
  CAMLreturn(r);
}

value p37_zuncompress(value src, value len) {
  CAMLparam2(src, len);
  CAMLlocal1(r);
  uLongf m = Long_val(len);
  r = caml_alloc_string(m);
  if (uncompress((Bytef *) Bytes_val(r), &m, (const Bytef *) String_val(src), caml_string_length(src)) != Z_OK || m != (uLongf) Long_val(len))
    caml_failwith("zuncompress");
  CAMLreturn(r);
}
