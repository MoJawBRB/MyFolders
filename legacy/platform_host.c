/* Desktop stand-ins for the PS5 services, used by the host test build. */
#include "platform.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "third_party/sqlite/sqlite3.h"

void plat_init(void) {}

void plat_notify(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  printf("[notify] ");
  vprintf(fmt, ap);
  printf("\n");
  va_end(ap);
  fflush(stdout);
}

int plat_launch_browser(const char *url) {
  printf("[browser] would open %s\n", url);
  fflush(stdout);
  return 0;
}

int plat_get_ip(char *buf, size_t n) {
  snprintf(buf, n, "127.0.0.1");
  return 0;
}

/* Pretend launcher. One game runs at a time, like on the console:
 *   HH_FAKE_RUNNING=PPSA02000      a game already running at start
 *   HH_FAKE_LAUNCH=TID=0x80940031  force an error code for a title */
static char g_game[16] = "";
static uint32_t g_game_id = 0;
static uint32_t g_next_id = 0x60000100;
static int g_game_init = 0;

static void game_init(void) {
  if (g_game_init) return;
  g_game_init = 1;
  const char *r = getenv("HH_FAKE_RUNNING");
  if (r && strlen(r) == 9) {
    snprintf(g_game, sizeof(g_game), "%s", r);
    g_game_id = g_next_id++;
  }
}

static int fake_code(const char *tid) {
  const char *m = getenv("HH_FAKE_LAUNCH");
  if (!m) return 0;
  const char *p = strstr(m, tid);
  if (!p || p[9] != '=') return 0;
  return (int)strtoul(p + 10, NULL, 16);
}

int plat_launch_app(const char *title_id, uint32_t *app_id) {
  game_init();
  *app_id = 0;
  int forced = fake_code(title_id);
  if (forced) {
    printf("[launch] %s -> 0x%08X (forced)\n", title_id, (unsigned)forced);
    fflush(stdout);
    return forced;
  }
  int game = strncmp(title_id, "NPXS", 4) != 0;
  if (game && g_game[0] && !strcmp(g_game, title_id)) {
    printf("[launch] %s is already running\n", title_id);
    fflush(stdout);
    return (int)LNC_ERR_ALREADY_RUNNING;
  }
  if (game && g_game[0]) {
    printf("[launch] %s refused: %s is running\n", title_id, g_game);
    fflush(stdout);
    return (int)LNC_ERR_KILL_NEEDED;
  }
  *app_id = g_next_id++;
  if (game) {
    snprintf(g_game, sizeof(g_game), "%s", title_id);
    g_game_id = *app_id;
  }
  printf("[launch] would start %s (app %08x)\n", title_id, *app_id);
  fflush(stdout);
  return 0;
}

int plat_app_id(const char *title_id, uint32_t *app_id) {
  game_init();
  if (g_game[0] && !strcmp(g_game, title_id)) {
    *app_id = g_game_id;
    return 0;
  }
  if (!strcmp(title_id, "NPXS40169")) { /* the browser showing the menu */
    *app_id = 0x60000001;
    return 0;
  }
  return -1;
}

int plat_running_game(char *title_id, size_t n, uint32_t *app_id) {
  game_init();
  if (!g_game[0]) return -1;
  snprintf(title_id, n, "%s", g_game);
  *app_id = g_game_id;
  return 0;
}

int plat_kill_app(uint32_t app_id, char *report, size_t n) {
  game_init();
  snprintf(report, n, "kill %08x -> ok", app_id);
  printf("[lnc] would close app %08x\n", app_id);
  fflush(stdout);
  if (app_id == g_game_id) {
    g_game[0] = '\0';
    g_game_id = 0;
  }
  return 0;
}

int plat_reload_shellui(void) {
  printf("[shellui] would restart SceShellUI\n");
  fflush(stdout);
  return 0;
}

/* Plays SceShellCore: registering a tile adds rows to app.db (on the Media
 * tab, like a real launcher tile); removing it deletes them. */
static sqlite3 *open_app_db(void) {
  const char *p = getenv("HH_APP_DB");
  sqlite3 *db = NULL;
  if (!p || sqlite3_open_v2(p, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
    if (db) sqlite3_close(db);
    return NULL;
  }
  sqlite3_busy_timeout(db, 5000);
  return db;
}

int plat_app_install(const char *title_id, const char *app_dir) {
  /* MF_FAIL file: "refuse" = error code, "silent" = says OK but adds nothing */
  if (getenv("MF_FAIL")) {
    char mode[16] = "";
    FILE *mf = fopen(getenv("MF_FAIL"), "r");
    if (mf) {
      if (!fgets(mode, sizeof(mode), mf)) mode[0] = 0;
      fclose(mf);
    }
    if (!strncmp(mode, "refuse", 6)) return (int)0x80B21234;
    if (!strncmp(mode, "silent", 6)) return 0;
  }
  char path[600], name[200] = "";
  snprintf(path, sizeof(path), "%s/%s/sce_sys/param.json", app_dir, title_id);
  FILE *f = fopen(path, "r");
  if (!f) return -1;
  char json[4096];
  size_t n = fread(json, 1, sizeof(json) - 1, f);
  fclose(f);
  json[n] = '\0';
  char *t = strstr(json, "\"titleName\":");
  if (t) {
    t += 12;
    while (*t == ' ' || *t == '"') t++;
    size_t i = 0;
    while (*t && *t != '"' && i < sizeof(name) - 1) name[i++] = *t++;
    name[i] = '\0';
  }
  snprintf(path, sizeof(path), "%s/%s/sce_sys/icon0.png", app_dir, title_id);
  struct stat st;
  if (stat(path, &st) || st.st_size < 100) return -2;
  sqlite3 *db = open_app_db();
  if (!db) return -3;
  sqlite3_stmt *q;
  char sql[300];
  if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table' AND name LIKE 'tbl_iconinfo_%'",
                         -1, &q, NULL) == SQLITE_OK) {
    while (sqlite3_step(q) == SQLITE_ROW) {
      sqlite3_stmt *ins;
      snprintf(sql, sizeof(sql),
               "INSERT OR REPLACE INTO \"%s\"(titleId, titleName, dispLocation, visible, installStatus) "
               "VALUES(?1, ?2, COALESCE((SELECT dispLocation FROM \"%s\" WHERE titleId=?1), 188), 1, 2)",
               (const char *)sqlite3_column_text(q, 0), (const char *)sqlite3_column_text(q, 0));
      if (sqlite3_prepare_v2(db, sql, -1, &ins, NULL) == SQLITE_OK) {
        sqlite3_bind_text(ins, 1, title_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(ins, 2, name, -1, SQLITE_TRANSIENT);
        sqlite3_step(ins);
        sqlite3_finalize(ins);
      }
    }
    sqlite3_finalize(q);
  }
  if (getenv("MF_RESHOW")) {
    char *q2 = sqlite3_mprintf("UPDATE \"%w\" SET visible=1, dispLocation=138 WHERE titleId='PPSA01325'", getenv("MF_RESHOW"));
    sqlite3_exec(db, q2, NULL, NULL, NULL);
    sqlite3_free(q2);
  }
  sqlite3_close(db);
  printf("[appinst] installed %s (%s)\n", title_id, name);
  fflush(stdout);
  return 0;
}

int plat_app_uninstall(const char *title_id) {
  sqlite3 *db = open_app_db();
  if (!db) return -3;
  sqlite3_stmt *q;
  char sql[300];
  if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table' AND name LIKE 'tbl_iconinfo_%'",
                         -1, &q, NULL) == SQLITE_OK) {
    while (sqlite3_step(q) == SQLITE_ROW) {
      sqlite3_stmt *del;
      snprintf(sql, sizeof(sql), "DELETE FROM \"%s\" WHERE titleId=?1",
               (const char *)sqlite3_column_text(q, 0));
      if (sqlite3_prepare_v2(db, sql, -1, &del, NULL) == SQLITE_OK) {
        sqlite3_bind_text(del, 1, title_id, -1, SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_finalize(del);
      }
    }
    sqlite3_finalize(q);
  }
  sqlite3_close(db);
  printf("[appinst] removed %s\n", title_id);
  fflush(stdout);
  return 0;
}
