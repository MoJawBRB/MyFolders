#include "migrate.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "folders.h"
#include "hider.h"
#include "log.h"
#include "strbuf.h"

#define V1_PORT 8097
#define V1_NAME_MAX 64

/* 1 if a copy of version 1 is listening. quit asks it to close. */
static int v1_running(int quit) {
  static const char msg[] = "POST /api/quit HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 0\r\n\r\n";
  int s = socket(AF_INET, SOCK_STREAM, 0), up = 0;
  if (s < 0) return 0;
  struct timeval tv = {1, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_port = htons(V1_PORT);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0) {
    char sink[256];
    up = 1;
    if (quit && send(s, msg, sizeof(msg) - 1, 0) > 0) recv(s, sink, sizeof(sink), 0);
  }
  close(s);
  return up;
}

static int write_json(hh_t *h, const char *path) {
  char tmp[400];
  struct stat st;
  if (stat(path, &st) == 0) return 0; /* never replace a newer list */
  strbuf_t sb;
  sb_init(&sb);
  sb_puts(&sb, "{\"folders\":[");
  sqlite3_stmt *f = NULL, *t = NULL;
  int ok = sqlite3_prepare_v2(h->db, "SELECT title_id, name FROM hh.folders ORDER BY created_at", -1, &f, NULL) == SQLITE_OK &&
           sqlite3_prepare_v2(h->db, "SELECT title_id FROM hh.folder_items WHERE folder=?1 ORDER BY pos", -1, &t, NULL) == SQLITE_OK;
  for (int n = 0; ok && sqlite3_step(f) == SQLITE_ROW; n++) {
    char name[256];
    snprintf(name, sizeof(name), "%s", (const char *)sqlite3_column_text(f, 1));
    if (strlen(name) > V1_NAME_MAX) { /* cut between letters */
      size_t e = V1_NAME_MAX;
      while (e > 0 && ((unsigned char)name[e] & 0xC0) == 0x80) e--;
      name[e] = '\0';
    }
    sb_printf(&sb, "%s{\"name\":", n ? "," : "");
    sb_json_str(&sb, name);
    sb_puts(&sb, ",\"titles\":[");
    sqlite3_reset(t);
    sqlite3_bind_text(t, 1, (const char *)sqlite3_column_text(f, 0), -1, SQLITE_TRANSIENT);
    for (int k = 0; sqlite3_step(t) == SQLITE_ROW; k++) {
      if (k) sb_puts(&sb, ",");
      sb_json_str(&sb, (const char *)sqlite3_column_text(t, 0));
    }
    sb_puts(&sb, "]}");
  }
  sqlite3_finalize(f);
  sqlite3_finalize(t);
  sb_puts(&sb, "]}\n");
  ok = ok && !sb.oom;
  if (ok) {
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *o = fopen(tmp, "wb");
    ok = o && fwrite(sb.data, 1, sb.len, o) == sb.len;
    if (o && fclose(o)) ok = 0;
    ok = ok && rename(tmp, path) == 0;
  }
  sb_free(&sb);
  return ok ? 0 : -1;
}

int mf1_migrate(const char *data_dir, const char *app_db, const char *app_dir,
                const char *json_path) {
  char state[300], log[300];
  struct stat st;
  hh_t h;
  snprintf(state, sizeof(state), "%s/state.db", data_dir);
  if (stat(state, &st)) return 0;
  snprintf(log, sizeof(log), "%s/log.txt", data_dir);
  hh_log_init(log);
  /* it may be adding a folder, which can take a minute and a half */
  for (int i = 0; i < 120 && v1_running(i % 10 == 0); i++) sleep(1);
  if (v1_running(0)) {
    hh_log("version 2: version 1 is still running, trying again at the next start");
    return -1;
  }
  folders_cfg_t cfg = {app_dir, V1_PORT, 1000};
  folders_init(&cfg);
  if (hh_open(&h, app_db, state)) {
    hh_log("version 2: couldn't open the databases: %s", h.err);
    return -1;
  }
  sqlite3_stmt *q = NULL;
  int have = 0, done = 0, rc = 0;
  if (sqlite3_prepare_v2(h.db, "SELECT count(*) FROM hh.folders", -1, &q, NULL) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW)
    have = sqlite3_column_int(q, 0);
  sqlite3_finalize(q);
  if (have > 0) {
    if (write_json(&h, json_path)) {
      hh_log("version 2: couldn't write the folder list, nothing was changed");
      rc = -1;
    } else {
      rc = folders_delete_all(&h, &done) ? -1 : done;
      hh_log("version 2: %d of %d old folder(s) moved, their games are visible again", done, have);
    }
  }
  hh_close(&h);
  if (rc >= 0) { /* done: later starts leave the console's database alone */
    char old[300];
    snprintf(old, sizeof(old), "%s/state-v1.db", data_dir);
    rename(state, old);
  }
  return rc;
}
