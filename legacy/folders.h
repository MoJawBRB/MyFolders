/* Folders: one home screen tile that opens a page listing several games.
 *
 * A folder is a small launcher tile installed at <app_dir>/FLDRnnnnn with a
 * param.json whose deeplink opens http://127.0.0.1:<port>/folder/FLDRnnnnn in
 * the PS5 browser. Games put in a folder are hidden from the home screen (the
 * game itself is never touched) and shown again when they leave the folder.
 */
#pragma once

#include <stddef.h>

#include "hider.h"
#include "strbuf.h"

#define FOLDER_MAX       99
#define FOLDER_ITEMS_MAX 300
#define FOLDER_NAME_MAX  120 /* bytes: 40 letters in any script */

typedef struct {
  const char *app_dir;   /* "/user/app" */
  int port;              /* for the tile's deeplink */
  int wait_ms;           /* how long the console gets to add a tile */
} folders_cfg_t;

void folders_init(const folders_cfg_t *cfg);
int  folders_is_folder(const char *tid);

/* JSON array of folders with their games. */
int  folders_list_json(hh_t *h, strbuf_t *sb);
/* JSON object for one folder; -1 if it doesn't exist. */
int  folders_get_json(hh_t *h, const char *tid, strbuf_t *sb);

/* Creates (tid empty) or updates a folder. items_csv = "PPSA01325,CUSA00900".
 * out_tid receives the folder id, note a warning if there is one. */
int  folders_save(hh_t *h, const char *tid, const char *name, const char *tab,
                  const char *color, const char *items_csv, char *out_tid,
                  char *note, size_t notesz);
int  folders_delete(hh_t *h, const char *tid);
int  folders_delete_all(hh_t *h, int *count);
int  folders_icon_path(const char *tid, char *out, size_t outsz);
/* Repair: reinstall missing tiles, put tiles back on their tab. */
int  folders_reapply(hh_t *h, int *fixed);
/* Folder id holding tid ("" if none). */
int  folders_of_title(hh_t *h, const char *tid, char *out, size_t outsz);
