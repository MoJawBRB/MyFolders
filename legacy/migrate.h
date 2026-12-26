/* Undoes MyFolders 1.x: its folders opened a browser page, and it hid games by
 * changing the home screen database. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Writes the old folders to json_path (unless that file exists), then shows
 * all their games again and removes the old tiles. Returns how many folders
 * were moved, 0 if there was nothing to do, -1 if something is left to do. */
int mf1_migrate(const char *data_dir, const char *app_db, const char *app_dir,
                const char *json_path);

#ifdef __cplusplus
}
#endif
