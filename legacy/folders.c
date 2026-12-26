#include "folders.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "icons.h"
#include "log.h"
#include "platform.h"

static struct {
  char app_dir[256];
  int port;
  int wait_ms;
} F;

#define GAMES_FULL 0x8A /* typical dispLocation of a Games tab tile */
#define MEDIA_FULL 0xBC /* typical dispLocation of a Media tab tile */

/* ------------------------------------------------------------------------- */
/* helpers                                                                   */
/* ------------------------------------------------------------------------- */

static void ferr(hh_t *h, const char *fmt, const char *a) {
  snprintf(h->err, sizeof(h->err), fmt, a ? a : "");
}

static sqlite3_stmt *prep(hh_t *h, const char *sql) {
  sqlite3_stmt *st = NULL;
  if (sqlite3_prepare_v2(h->db, sql, -1, &st, NULL) != SQLITE_OK) {
    ferr(h, "Database error: %s", sqlite3_errmsg(h->db));
    return NULL;
  }
  return st;
}

static int run1(hh_t *h, const char *sql, const char *a, const char *b) {
  sqlite3_stmt *st = prep(h, sql);
  if (!st) return -1;
  if (a) sqlite3_bind_text(st, 1, a, -1, SQLITE_TRANSIENT);
  if (b) sqlite3_bind_text(st, 2, b, -1, SQLITE_TRANSIENT);
  int rc = sqlite3_step(st);
  sqlite3_finalize(st);
  if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
    ferr(h, "Database error: %s", sqlite3_errmsg(h->db));
    return -1;
  }
  return 0;
}

static long long count1(hh_t *h, const char *sql, const char *a) {
  sqlite3_stmt *st = prep(h, sql);
  long long n = 0;
  if (!st) return 0;
  if (a) sqlite3_bind_text(st, 1, a, -1, SQLITE_TRANSIENT);
  if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int64(st, 0);
  sqlite3_finalize(st);
  return n;
}

static int col_exists(hh_t *h, const char *table, const char *col) {
  sqlite3_stmt *st = prep(h, "SELECT count(*) FROM pragma_table_info(?1, 'main') WHERE name=?2");
  int n = 0;
  if (!st) return 0;
  sqlite3_bind_text(st, 1, table, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 2, col, -1, SQLITE_TRANSIENT);
  if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
  sqlite3_finalize(st);
  return n > 0;
}

int folders_is_folder(const char *tid) {
  return tid && strncmp(tid, FOLDER_PREFIX, 4) == 0 && hh_valid_tid(tid);
}

static int write_file(const char *path, const void *data, size_t len) {
  char tmp[600];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  int ok = fwrite(data, 1, len, f) == len;
  ok = (fclose(f) == 0) && ok;
  if (!ok || rename(tmp, path)) {
    unlink(tmp);
    return -1;
  }
  chmod(path, 0777);
  return 0;
}

static void mkdirs(const char *path) {
  char tmp[512];
  snprintf(tmp, sizeof(tmp), "%s", path);
  for (char *p = tmp + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      mkdir(tmp, 0777);
      *p = '/';
    }
  }
  mkdir(tmp, 0777);
}

void folders_init(const folders_cfg_t *cfg) {
  snprintf(F.app_dir, sizeof(F.app_dir), "%s", cfg->app_dir);
  F.port = cfg->port;
  F.wait_ms = cfg->wait_ms;
}

int folders_icon_path(const char *tid, char *out, size_t outsz) {
  if (!folders_is_folder(tid)) return -1;
  snprintf(out, outsz, "%s/%s/sce_sys/icon0.png", F.app_dir, tid);
  struct stat st;
  return stat(out, &st) == 0 ? 0 : -1;
}

/* Name + recency of a title as the home screen shows it. */
static void title_info(hh_t *h, const char *tid, char *name, size_t namesz, long long *recent) {
  name[0] = '\0';
  *recent = 0;
  char sql[600];
  for (int i = 0; i < h->nusers && !name[0]; i++) {
    char icon_t[96], con_t[96];
    snprintf(icon_t, sizeof(icon_t), "tbl_iconinfo_%s", h->users[i]);
    snprintf(con_t, sizeof(con_t), "tbl_concepticoninfo_%s", h->users[i]);
    int has_con = col_exists(h, con_t, "conceptName") && col_exists(h, icon_t, "localConceptId");
    int has_name = col_exists(h, icon_t, "titleName");
    int has_acc = col_exists(h, icon_t, "lastAccessIndex");
    snprintf(sql, sizeof(sql),
             "SELECT %s, %s FROM main.\"%s\" i %s%s%s WHERE i.titleId=?1 LIMIT 1",
             has_con ? (has_name ? "coalesce(nullif(c.conceptName,''), i.titleName)" : "c.conceptName")
                     : (has_name ? "i.titleName" : "NULL"),
             has_acc ? "i.lastAccessIndex" : "0", icon_t,
             has_con ? "LEFT JOIN main.\"" : "", has_con ? con_t : "",
             has_con ? "\" c ON c.localConceptId = i.localConceptId" : "");
    sqlite3_stmt *st = prep(h, sql);
    if (!st) continue;
    sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
      const char *n = (const char *)sqlite3_column_text(st, 0);
      if (n) snprintf(name, namesz, "%s", n);
      *recent = sqlite3_column_int64(st, 1);
    }
    sqlite3_finalize(st);
  }
  if (!name[0]) snprintf(name, namesz, "%s", tid);
}

static int tile_present(hh_t *h, const char *tid) {
  char sql[200];
  for (int i = 0; i < h->nusers; i++) {
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM main.\"tbl_iconinfo_%s\" WHERE titleId=?1",
             h->users[i]);
    if (count1(h, sql, tid) > 0) return 1;
  }
  return 0;
}

/* Puts the folder tile on the chosen tab and makes it visible.
 * Returns 1 if something had to change. */
static int place_tile(hh_t *h, const char *tid, const char *tab) {
  int games = strcmp(tab, "media") != 0;
  int set = games ? HH_BIT_GAMES : HH_BIT_MEDIA, clr = games ? HH_BIT_MEDIA : HH_BIT_GAMES;
  int full = games ? GAMES_FULL : MEDIA_FULL;
  char sql[400], expr[200];
  snprintf(expr, sizeof(expr),
           "CASE WHEN (dispLocation & ~6) = 0 THEN %d ELSE ((dispLocation | %d) & ~%d) END",
           full, set, clr);
  int changed = 0;
  for (int i = 0; i < h->nusers; i++) {
    const char *u = h->users[i];
    snprintf(sql, sizeof(sql),
             "SELECT count(*) FROM main.\"tbl_iconinfo_%s\" WHERE titleId=?1 AND "
             "(visible = 0%s)",
             u, h->has_disp[i] ? games ? " OR (dispLocation & 2) = 0 OR (dispLocation & 4) != 0"
                                       : " OR (dispLocation & 4) = 0 OR (dispLocation & 2) != 0"
                               : "");
    if (count1(h, sql, tid) == 0) continue;
    changed = 1;
    if (h->has_disp[i])
      snprintf(sql, sizeof(sql),
               "UPDATE main.\"tbl_iconinfo_%s\" SET visible=1, dispLocation=%s WHERE titleId=?1", u, expr);
    else
      snprintf(sql, sizeof(sql), "UPDATE main.\"tbl_iconinfo_%s\" SET visible=1 WHERE titleId=?1", u);
    run1(h, sql, tid, NULL);
  }
  if (changed && col_exists(h, "tbl_contentinfo", "dispLocation")) {
    snprintf(sql, sizeof(sql), "UPDATE main.tbl_contentinfo SET dispLocation=%s WHERE titleId=?1", expr);
    run1(h, sql, tid, NULL);
  }
  return changed;
}

/* ------------------------------------------------------------------------- */
/* tile files                                                                */
/* ------------------------------------------------------------------------- */

static int table_exists(hh_t *h, const char *name) {
  return count1(h, "SELECT count(*) FROM main.sqlite_master WHERE type='table' AND name=?1", name) > 0;
}

/* 1 if the tile tables can be read and hold tiles. A busy or half-written
 * database must not be mistaken for "every folder tile is gone". */
static int db_answers(hh_t *h) {
  char sql[200];
  for (int i = 0; i < h->nusers; i++) {
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM main.\"tbl_iconinfo_%s\"", h->users[i]);
    if (count1(h, sql, NULL) > 0) return 1;
  }
  return 0;
}

/* Takes the rows of one of OUR tiles out of the home screen database. Only
 * used when the console's own uninstall left them behind. */
static void purge_tile_rows(hh_t *h, const char *tid) {
  if (!folders_is_folder(tid)) return;
  char sql[240], cid[64], t[96];
  snprintf(cid, sizeof(cid), "cid:local:%s", tid);
  for (int i = 0; i < h->nusers; i++) {
    snprintf(sql, sizeof(sql), "DELETE FROM main.\"tbl_iconinfo_%s\" WHERE titleId=?1", h->users[i]);
    run1(h, sql, tid, NULL);
    snprintf(t, sizeof(t), "tbl_concepticoninfo_%s", h->users[i]);
    if (table_exists(h, t) && col_exists(h, t, "localConceptId")) {
      snprintf(sql, sizeof(sql), "DELETE FROM main.\"%s\" WHERE localConceptId=?1", t);
      run1(h, sql, cid, NULL);
    }
  }
  if (table_exists(h, "tbl_conceptmetadata") && col_exists(h, "tbl_conceptmetadata", "localConceptId"))
    run1(h, "DELETE FROM main.tbl_conceptmetadata WHERE localConceptId=?1", cid, NULL);
  if (table_exists(h, "tbl_contentinfo"))
    run1(h, "DELETE FROM main.tbl_contentinfo WHERE titleId=?1", tid, NULL);
}

static void remove_tile_files(const char *tid) {
  static const char *const names[] = {"sce_sys/param.json", "sce_sys/icon0.png"};
  char p[500];
  for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
    snprintf(p, sizeof(p), "%s/%s/%s", F.app_dir, tid, names[i]);
    unlink(p);
  }
  snprintf(p, sizeof(p), "%s/%s/sce_sys", F.app_dir, tid);
  rmdir(p);
  snprintf(p, sizeof(p), "%s/%s", F.app_dir, tid);
  rmdir(p);
}

typedef struct {
  char name[FOLDER_NAME_MAX + 8];
  char tab[8];
  char color[16];
} rec_t;

static int read_rec(hh_t *h, const char *tid, rec_t *r) {
  memset(r, 0, sizeof(*r));
  if (!folders_is_folder(tid)) return -1;
  sqlite3_stmt *st = prep(h, "SELECT name, tab, color FROM hh.folders WHERE title_id=?1");
  if (!st) return -1;
  sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
  int ok = sqlite3_step(st) == SQLITE_ROW;
  if (ok) {
    snprintf(r->name, sizeof(r->name), "%s", (const char *)sqlite3_column_text(st, 0));
    snprintf(r->tab, sizeof(r->tab), "%s", (const char *)sqlite3_column_text(st, 1));
    snprintf(r->color, sizeof(r->color), "%s", (const char *)sqlite3_column_text(st, 2));
  }
  sqlite3_finalize(st);
  return ok ? 0 : -1;
}

/* param.json: a launcher whose "game" is our folder page. The field values
 * for each tab are the ones Home Screen Manager found to work on consoles. */
static int write_param(const char *tid, const rec_t *r, const char *path) {
  int media = strcmp(r->tab, "media") == 0;
  strbuf_t pj;
  sb_init(&pj);
  sb_printf(&pj,
            "{\n  \"ageLevel\": {\"default\": 0},\n"
            "  \"applicationCategoryType\": %d,\n"
            "  \"applicationDrmType\": \"free\",\n"
            "  \"attribute\": 1644167168,\n  \"attribute2\": 0,\n  \"attribute3\": 1048576,\n"
            "  \"conceptId\": \"%s\",\n  \"contentBadgeType\": 1,\n"
            "  \"contentId\": \"UP9000-%s_00-MYFOLDERS0000001\",\n"
            "  \"contentVersion\": \"01.000.000\",\n  \"downloadDataSize\": 256,\n"
            "  \"gameIntent\": {\"permittedIntents\": [{\"intentType\": \"launchActivity\"}]},\n"
            "  \"deeplinkUri\": \"http://127.0.0.1:%d/folder/%s\",\n"
            "  \"localizedParameters\": {\n    \"defaultLanguage\": \"en-US\",\n"
            "    \"en-US\": {\"titleName\": ",
            media ? 65536 : 67108864, tid + 4, tid, F.port, tid);
  sb_json_str(&pj, r->name);
  sb_printf(&pj,
            "}\n  },\n  \"masterVersion\": \"01.00\",\n"
            "  \"requiredSystemSoftwareVersion\": \"0x0000000000000000\",\n"
            "  \"sdkVersion\": \"0x0000000000000000\",\n  \"versionFileUri\": \"\",\n"
            "  \"titleId\": \"%s\"\n}\n", tid);
  int rc = pj.oom ? -1 : write_file(path, pj.data, pj.len);
  sb_free(&pj);
  return rc;
}

/* Writes param.json and the cover: a collage of the first four games, taken
 * from first[] (nfirst of them) or, when that is NULL, from the records. */
static int write_tile(hh_t *h, const char *tid, char (*first)[16], int nfirst) {
  rec_t r;
  if (read_rec(h, tid, &r)) {
    ferr(h, "Folder %s not found.", tid);
    return -1;
  }
  char dir[400], path[520];
  snprintf(dir, sizeof(dir), "%s/%s/sce_sys", F.app_dir, tid);
  mkdirs(dir);
  snprintf(path, sizeof(path), "%s/param.json", dir);
  if (write_param(tid, &r, path)) {
    ferr(h, "Couldn't write %.400s.", path);
    return -1;
  }

  char paths[4][512];
  const char *ptrs[4] = {NULL, NULL, NULL, NULL};
  int n = 0;
  for (; first && n < nfirst && n < 4; n++)
    if (hh_icon_path(h, first[n], paths[n], sizeof(paths[n])) == 0) ptrs[n] = paths[n];
  sqlite3_stmt *st = first ? NULL : prep(h, "SELECT title_id FROM hh.folder_items WHERE folder=?1 ORDER BY pos LIMIT 4");
  if (st) {
    sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW && n < 4) {
      const char *it = (const char *)sqlite3_column_text(st, 0);
      if (it && hh_icon_path(h, it, paths[n], sizeof(paths[n])) == 0) ptrs[n] = paths[n];
      n++;
    }
    sqlite3_finalize(st);
  }
  unsigned char *png = NULL;
  size_t png_len = 0;
  if (icon_collage(ptrs, n, r.color, &png, &png_len)) {
    ferr(h, "Couldn't draw the folder picture.%s", "");
    return -1;
  }
  snprintf(path, sizeof(path), "%s/icon0.png", dir);
  int rc = write_file(path, png, png_len);
  if (rc) {
    ferr(h, "Couldn't write %.400s.", path);
  } else {
    /* the console may show its own copy of the picture: refresh that too */
    char meta[64], shown[512];
    snprintf(meta, sizeof(meta), "/user/appmeta/%s/", tid);
    if (hh_icon_path(h, tid, shown, sizeof(shown)) == 0 && !strncmp(shown, meta, strlen(meta)))
      write_file(shown, png, png_len);
  }
  free(png);
  return rc;
}

/* Registers the tile and puts it on its tab. 0 only once the console's
 * database really has it. */
static int install_tile(hh_t *h, const char *tid, char (*first)[16], int nfirst) {
  rec_t r;
  if (read_rec(h, tid, &r) || write_tile(h, tid, first, nfirst)) {
    hh_log("folder %s: writing tile files failed: %s", tid, h->err);
    return -1;
  }
  int err = plat_app_install(tid, F.app_dir);
  hh_log("folder %s: app install returned 0x%08X", tid, (unsigned)err);
  if (err) {
    char msg[64];
    snprintf(msg, sizeof(msg), "0x%08X", (unsigned)err);
    ferr(h, "The console refused to add the folder tile (error %s).", msg);
    return -1;
  }
  int waited = 0;
  for (; waited < F.wait_ms / 200 && !tile_present(h, tid); waited++) usleep(200000);
  if (!tile_present(h, tid)) {
    hh_log("folder %s: tile not in app.db after %d ms", tid, waited * 200);
    ferr(h, "The console didn't add the folder tile to the home screen.%s", "");
    return -1;
  }
  int moved = place_tile(h, tid, r.tab);
  hh_log("folder %s: on the home screen after %d ms, %s tab (changed=%d)", tid, waited * 200, r.tab, moved);
  /* an install makes some consoles show games that are inside folders again */
  int again = 0;
  hh_reapply(h, &again);
  if (again) hh_log("folder %s: %d game(s) hidden again after the install", tid, again);
  return 0;
}

/* Takes the tile off the home screen, whatever state it is in. */
static void uninstall_tile(hh_t *h, const char *tid) {
  int un = plat_app_uninstall(tid);
  for (int i = 0; i < 10 && !un && tile_present(h, tid); i++) usleep(200000);
  int left = tile_present(h, tid);
  if (left) purge_tile_rows(h, tid);
  hh_log("folder %s: tile removed (uninstall 0x%08X%s)", tid, (unsigned)un, left ? ", leftover rows cleaned" : "");
  remove_tile_files(tid);
}

/* ------------------------------------------------------------------------- */
/* JSON                                                                      */
/* ------------------------------------------------------------------------- */

static void folder_json(hh_t *h, const char *tid, strbuf_t *sb) {
  sqlite3_stmt *st = prep(h, "SELECT name, tab, color FROM hh.folders WHERE title_id=?1");
  if (!st) return;
  sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
  if (sqlite3_step(st) != SQLITE_ROW) {
    sqlite3_finalize(st);
    return;
  }
  sb_printf(sb, "{\"id\":\"%s\",\"name\":", tid);
  sb_json_str(sb, (const char *)sqlite3_column_text(st, 0));
  sb_puts(sb, ",\"tab\":");
  sb_json_str(sb, (const char *)sqlite3_column_text(st, 1));
  sb_puts(sb, ",\"color\":");
  sb_json_str(sb, (const char *)sqlite3_column_text(st, 2));
  sqlite3_finalize(st);
  char fname[200];
  long long frecent = 0;
  title_info(h, tid, fname, sizeof(fname), &frecent); /* the folder tile's home-screen order */
  sb_printf(sb, ",\"recent\":%lld", frecent);
  sb_printf(sb, ",\"installed\":%s,\"items\":[", tile_present(h, tid) ? "true" : "false");

  st = prep(h, "SELECT title_id FROM hh.folder_items WHERE folder=?1 ORDER BY pos");
  int first = 1;
  if (st) {
    sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
      const char *it = (const char *)sqlite3_column_text(st, 0);
      char name[200];
      long long recent;
      title_info(h, it, name, sizeof(name), &recent);
      sb_printf(sb, "%s{\"id\":\"%s\",\"name\":", first ? "" : ",", it);
      sb_json_str(sb, name);
      sb_printf(sb, ",\"recent\":%lld,\"installed\":%s}", recent, tile_present(h, it) ? "true" : "false");
      first = 0;
    }
    sqlite3_finalize(st);
  }
  sb_puts(sb, "]}");
}

int folders_list_json(hh_t *h, strbuf_t *sb) {
  sqlite3_stmt *st = prep(h, "SELECT title_id FROM hh.folders ORDER BY created_at, title_id");
  if (!st) return -1;
  char ids[FOLDER_MAX][16];
  int n = 0;
  while (sqlite3_step(st) == SQLITE_ROW && n < FOLDER_MAX)
    snprintf(ids[n++], 16, "%s", (const char *)sqlite3_column_text(st, 0));
  sqlite3_finalize(st);
  sb_puts(sb, "[");
  for (int i = 0; i < n; i++) {
    if (i) sb_puts(sb, ",");
    folder_json(h, ids[i], sb);
  }
  sb_puts(sb, "]");
  return 0;
}

int folders_get_json(hh_t *h, const char *tid, strbuf_t *sb) {
  if (!folders_is_folder(tid) ||
      count1(h, "SELECT count(*) FROM hh.folders WHERE title_id=?1", tid) == 0) {
    ferr(h, "That folder doesn't exist.%s", "");
    return -1;
  }
  folder_json(h, tid, sb);
  return 0;
}

int folders_of_title(hh_t *h, const char *tid, char *out, size_t outsz) {
  out[0] = '\0';
  sqlite3_stmt *st = prep(h, "SELECT folder FROM hh.folder_items WHERE title_id=?1");
  if (!st) return -1;
  sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
  if (sqlite3_step(st) == SQLITE_ROW) snprintf(out, outsz, "%.15s", sqlite3_column_text(st, 0));
  sqlite3_finalize(st);
  return 0;
}

/* ------------------------------------------------------------------------- */
/* save / delete                                                             */
/* ------------------------------------------------------------------------- */

static int clean_name(const char *in, char *out, size_t outsz) {
  while (*in == ' ') in++;
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < outsz; p++) {
    if (*p < 0x20 || *p == 0x7f) continue;
    out[n++] = (char)*p;
  }
  while (n && out[n - 1] == ' ') n--;
  /* never cut a UTF-8 sequence in half */
  while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80 && n == outsz - 1) n--;
  out[n] = '\0';
  return n > 0 && n <= FOLDER_NAME_MAX ? 0 : -1;
}

/* Numbers are never used twice: consoles are slow to install a tile whose
 * number was deleted before. */
static int next_folder_id(hh_t *h, char *tid, size_t n) {
  long long num = count1(h, "SELECT val FROM hh.meta WHERE key=?1", "last_number");
  if (num < 100) num = 100;
  for (num++; num > 0 && num < 99999; num++) {
    snprintf(tid, n, FOLDER_PREFIX "%05d", (int)num);
    if (count1(h, "SELECT count(*) FROM hh.folders WHERE title_id=?1", tid) == 0 && !tile_present(h, tid)) {
      char v[24];
      snprintf(v, sizeof(v), "%lld", num);
      return run1(h, "INSERT OR REPLACE INTO hh.meta(key, val) VALUES(?1, CAST(?2 AS INTEGER))", "last_number", v);
    }
  }
  return -1;
}

/* "PPSA01325,CUSA00900" -> checked, de-duplicated title ids. */
static int parse_items(const char *csv, char (*items)[16]) {
  int n = 0;
  const char *p = csv ? csv : "";
  while (*p && n < FOLDER_ITEMS_MAX) {
    size_t len = strcspn(p, ",");
    char t[32];
    if (len > 0 && len < sizeof(t)) {
      memcpy(t, p, len);
      t[len] = '\0';
      int dup = 0;
      for (int i = 0; i < n; i++) dup |= !strcmp(items[i], t);
      if (!dup && hh_valid_tid(t) && strncmp(t, "NPXS", 4) && !folders_is_folder(t) && !hh_is_internal(t))
        snprintf(items[n++], 16, "%.15s", t);
    }
    p += len;
    if (*p == ',') p++;
  }
  return n;
}

typedef struct {
  char items[FOLDER_ITEMS_MAX][16];
  char removed[FOLDER_ITEMS_MAX][16];
  char touched[FOLDER_MAX][16]; /* other folders that lost games to this one */
  int n, nrem, ntouch;
} save_t;

/* The folder's records, in one transaction. */
static int save_records(hh_t *h, const char *tid, const rec_t *r, save_t *s) {
  sqlite3_stmt *st = prep(h,
      "INSERT INTO hh.folders(title_id, name, tab, color, created_at) "
      "VALUES(?1, ?2, ?3, ?4, datetime('now')) ON CONFLICT(title_id) DO UPDATE SET "
      "name=excluded.name, color=excluded.color");
  if (!st) return -1;
  sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 2, r->name, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 3, r->tab, -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 4, r->color, -1, SQLITE_TRANSIENT);
  int rc = sqlite3_step(st);
  sqlite3_finalize(st);
  if (rc != SQLITE_DONE) goto dberr;

  st = prep(h, "SELECT title_id FROM hh.folder_items WHERE folder=?1");
  if (!st) return -1;
  sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
  while (sqlite3_step(st) == SQLITE_ROW && s->nrem < FOLDER_ITEMS_MAX) {
    const char *it = (const char *)sqlite3_column_text(st, 0);
    int keep = 0;
    for (int i = 0; i < s->n && !keep; i++) keep = !strcmp(s->items[i], it);
    if (!keep) snprintf(s->removed[s->nrem++], 16, "%s", it);
  }
  sqlite3_finalize(st);
  for (int i = 0; i < s->nrem; i++)
    if (run1(h, "DELETE FROM hh.folder_items WHERE title_id=?1", s->removed[i], NULL)) return -1;

  for (int i = 0; i < s->n; i++) {
    char other[16] = "";
    folders_of_title(h, s->items[i], other, sizeof(other));
    if (other[0] && strcmp(other, tid)) {
      int seen = 0;
      for (int k = 0; k < s->ntouch; k++) seen |= !strcmp(s->touched[k], other);
      if (!seen && s->ntouch < FOLDER_MAX) snprintf(s->touched[s->ntouch++], 16, "%s", other);
    }
    st = prep(h, "INSERT INTO hh.folder_items(title_id, folder, pos) VALUES(?1, ?2, ?3) "
                 "ON CONFLICT(title_id) DO UPDATE SET folder=excluded.folder, pos=excluded.pos");
    if (!st) return -1;
    sqlite3_bind_text(st, 1, s->items[i], -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, tid, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(st, 3, i);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) goto dberr;
  }
  return 0;
dberr:
  ferr(h, "Database error: %s", sqlite3_errmsg(h->db));
  return -1;
}

int folders_save(hh_t *h, const char *tid_in, const char *name_in, const char *tab,
                 const char *color, const char *items_csv, char *out_tid,
                 char *note, size_t notesz) {
  note[0] = '\0';
  int is_new = !(tid_in && tid_in[0]);
  rec_t r, old;
  memset(&r, 0, sizeof(r));
  if (h->nusers == 0) {
    ferr(h, "This firmware's home screen database isn't supported. Nothing was changed.%s", "");
    return -1;
  }
  if (!name_in || clean_name(name_in, r.name, sizeof(r.name))) {
    ferr(h, "Give the folder a name (up to %s letters).", "40");
    return -1;
  }
  if (!is_new && read_rec(h, tid_in, &old)) {
    ferr(h, "That folder doesn't exist.%s", "");
    return -1;
  }
  int install = is_new || strcmp(old.name, r.name) || !tile_present(h, tid_in);
  char game[64];
  uint32_t app;
  if (install && plat_running_game(game, sizeof(game), &app) == 0) {
    /* newer firmware checks every installed app for this, the open one too */
    ferr(h, "A game is running. Close it first, then save the folder again.%s", "");
    return -1;
  }
  /* the tab is chosen once: moving a tile later can leave its old one behind */
  snprintf(r.tab, sizeof(r.tab), "%s", !is_new ? old.tab : tab && !strcmp(tab, "media") ? "media" : "games");
  snprintf(r.color, sizeof(r.color), "%s", icon_valid_color(color ? color : "") ? color : "blue");

  save_t *s = calloc(1, sizeof(*s));
  if (!s) {
    ferr(h, "Out of memory.%s", "");
    return -1;
  }
  s->n = parse_items(items_csv, s->items);
  char tid[16];
  if (s->n == 0) {
    ferr(h, "Choose at least one game.%s", "");
    goto fail;
  }
  if (!is_new) {
    snprintf(tid, sizeof(tid), "%s", tid_in);
  } else if (count1(h, "SELECT count(*) FROM hh.folders", NULL) >= FOLDER_MAX) {
    ferr(h, "You already have the maximum of %s folders.", "99");
    goto fail;
  } else if (next_folder_id(h, tid, sizeof(tid))) {
    ferr(h, "Couldn't choose a number for the folder.%s", "");
    goto fail;
  }
  hh_log("folder %s: saving %s, %d game(s), %s tab", tid, is_new ? "(new)" : "(edit)", s->n, r.tab);

  if (is_new) {
    /* 1. the tile first, with an empty record. Games are only hidden once it
     *    is really on the home screen, so a failed install hides nothing. */
    save_t *none = calloc(1, sizeof(*none));
    int rc = none ? save_records(h, tid, &r, none) : -1;
    free(none);
    if (rc) goto fail;
    if (install_tile(h, tid, s->items, s->n)) {
      char why[sizeof(h->err)];
      memcpy(why, h->err, sizeof(why));
      uninstall_tile(h, tid);
      run1(h, "DELETE FROM hh.folders WHERE title_id=?1", tid, NULL);
      snprintf(h->err, sizeof(h->err), "%.400s No games were hidden.", why);
      goto fail;
    }
  }

  /* 2. the games */
  if (run1(h, "BEGIN IMMEDIATE", NULL, NULL)) goto fail;
  if (save_records(h, tid, &r, s) || run1(h, "COMMIT", NULL, NULL)) {
    char why[sizeof(h->err)];
    memcpy(why, h->err, sizeof(why));
    run1(h, "ROLLBACK", NULL, NULL);
    memcpy(h->err, why, sizeof(why));
    goto fail;
  }
  int missing = 0;
  for (int i = 0; i < s->n; i++) {
    if (tile_present(h, s->items[i])) missing += hh_hide(h, s->items[i]) != 0;
    else /* not installed now: hidden as soon as it is back */
      run1(h, "INSERT OR IGNORE INTO hh.wanted(title_id, hidden_at) VALUES(?1, datetime('now'))", s->items[i], NULL);
  }
  for (int i = 0; i < s->nrem; i++) hh_unhide(h, s->removed[i]);

  /* 3. name and cover. Only a new name needs the console's installer. */
  int rc = !is_new && install ? install_tile(h, tid, NULL, 0) : write_tile(h, tid, NULL, 0);
  if (rc) snprintf(note, notesz, "The games were saved, but the tile couldn't be updated: %.200s", h->err);
  else if (missing) snprintf(note, notesz, "%d game(s) couldn't be hidden from the home screen.", missing);
  for (int k = 0; k < s->ntouch; k++) write_tile(h, s->touched[k], NULL, 0);
  hh_log("folder %s: saved, %d hide failure(s), %d game(s) taken out", tid, missing, s->nrem);
  snprintf(out_tid, 16, "%s", tid);
  free(s);
  return 0;

fail:
  hh_log("folder save failed: %s", h->err);
  free(s);
  return -1;
}

int folders_delete(hh_t *h, const char *tid) {
  rec_t r;
  if (read_rec(h, tid, &r)) {
    ferr(h, "That folder doesn't exist.%s", "");
    return -1;
  }
  /* games come back first, so nothing can go missing if a later step fails */
  char (*show)[16] = calloc(FOLDER_ITEMS_MAX, 16);
  int n = 0, bad = 0;
  if (!show) return -1;
  sqlite3_stmt *st = prep(h, "SELECT title_id FROM hh.folder_items WHERE folder=?1");
  if (st) {
    sqlite3_bind_text(st, 1, tid, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW && n < FOLDER_ITEMS_MAX)
      snprintf(show[n++], 16, "%s", sqlite3_column_text(st, 0));
    sqlite3_finalize(st);
  }
  for (int i = 0; i < n; i++) bad += hh_unhide(h, show[i]) != 0;
  free(show);
  if (bad) {
    hh_log("folder %s: delete stopped, %d game(s) couldn't be shown: %s", tid, bad, h->err);
    return -1; /* the folder stays, so it can be tried again */
  }
  if (run1(h, "DELETE FROM hh.folder_items WHERE folder=?1", tid, NULL) ||
      run1(h, "DELETE FROM hh.folders WHERE title_id=?1", tid, NULL))
    return -1;
  uninstall_tile(h, tid);
  hh_log("folder %s: deleted, %d game(s) shown again", tid, n);
  return 0;
}

int folders_delete_all(hh_t *h, int *count) {
  char ids[FOLDER_MAX][16];
  int n = 0, rc = 0;
  *count = 0;
  sqlite3_stmt *st = prep(h, "SELECT title_id FROM hh.folders");
  if (!st) return -1;
  while (sqlite3_step(st) == SQLITE_ROW && n < FOLDER_MAX)
    snprintf(ids[n++], 16, "%s", sqlite3_column_text(st, 0));
  sqlite3_finalize(st);
  for (int i = 0; i < n; i++) {
    if (folders_delete(h, ids[i])) rc = -1;
    else (*count)++;
  }
  return rc;
}

int folders_reapply(hh_t *h, int *fixed) {
  static int failures; /* stop asking the installer if it keeps refusing */
  *fixed = 0;
  if (h->nusers == 0 || !db_answers(h)) return 0;
  sqlite3_stmt *st = prep(h, "SELECT title_id, tab FROM hh.folders");
  if (!st) return -1;
  char ids[FOLDER_MAX][16], tabs[FOLDER_MAX][8];
  int n = 0;
  while (sqlite3_step(st) == SQLITE_ROW && n < FOLDER_MAX) {
    snprintf(ids[n], 16, "%s", sqlite3_column_text(st, 0));
    snprintf(tabs[n++], 8, "%s", sqlite3_column_text(st, 1));
  }
  sqlite3_finalize(st);
  for (int i = 0; i < n; i++) {
    char p[500], game[64];
    uint32_t app;
    struct stat sb;
    snprintf(p, sizeof(p), "%s/%s/sce_sys/param.json", F.app_dir, ids[i]);
    if (!tile_present(h, ids[i]) || stat(p, &sb) != 0) {
      if (failures >= 3 || plat_running_game(game, sizeof(game), &app) == 0) continue;
      if (install_tile(h, ids[i], NULL, 0) == 0) (*fixed)++;
      else failures++;
    } else if (place_tile(h, ids[i], tabs[i])) {
      (*fixed)++;
    }
  }
  return 0;
}
