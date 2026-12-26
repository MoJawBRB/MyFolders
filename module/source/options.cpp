/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
*/

// Ported from etaHEN and nexHEN.
// Modified for MyFolders in December 2026: only what home screen folders need.

#include "globals.h"
#include "log.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "nav_patch.h"
#include "pages.h"
#include "shellui_hooks.h"
#include "utilities.h"

static std::string option_title_id(const std::string &url) {
  const size_t fragment = url.find('#');
  const size_t end = std::min(fragment, url.size());
  for (const char *key : {"titleid=", "id="}) {
    size_t at = url.find('?');
    while (at < end) {
      const size_t start = at + 1;
      at = std::min(url.find('&', start), end);
      const size_t n = strlen(key);
      if (at - start != n + 9 ||
          strncasecmp(url.data() + start, key, n) != 0)
        continue;
      std::string title = url.substr(start + n, 9);
      if (std::all_of(title.begin(), title.end(),
                      [](unsigned char c) { return isalnum(c); }))
        return title;
    }
  }

  return {};
}

static void add_option_entry(MonoObject *inst, MonoObject *array,
                             const char *id, const std::string &label,
                             const std::string &url, MonoString *actionId,
                             MonoObject *subMenu, bool enable) {
  MonoRoot id_root(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, id)));
  MonoRoot label_root(reinterpret_cast<MonoObject *>(
      mono_string_new(Root_Domain, label.c_str())));
  MonoRoot url_root(reinterpret_cast<MonoObject *>(
      mono_string_new(Root_Domain, url.c_str())));

  createJson_orig(inst, array, reinterpret_cast<MonoString *>(id_root.get()),
                  reinterpret_cast<MonoString *>(label_root.get()),
                  reinterpret_cast<MonoString *>(url_root.get()), actionId,
                  nullptr, subMenu, enable);
}

void create_json_detour(MonoObject *inst, MonoObject *array, MonoString *id,
                        MonoString *label, MonoString *actionUrl,
                        MonoString *actionId, MonoString *messageId,
                        MonoObject *subMenu, bool enable) {
  std::string id_string = Mono_to_String(id);
  std::string url = Mono_to_String(actionUrl);
  std::string title = option_title_id(url);
  std::string folder_title;
  MonoRoot array_root(array), sub_root(subMenu);
  MonoRoot action_root(reinterpret_cast<MonoObject *>(actionId));

  switch (folder_menu_step(title, &folder_title)) {
  case FolderMenuStep::Start: {
    MonoRoot no_action(
        reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, "")));
    MonoString *action = reinterpret_cast<MonoString *>(no_action.get());
    std::string suffix = "&titleid=" + folder_title;

    add_option_entry(inst, array, "MENU_ID_FOLDER_EDIT", "Edit Folder",
                     std::string(NAME) + "?FolderEdit" + suffix, action,
                     nullptr, true);

    add_option_entry(inst, array, "MENU_ID_FOLDER_RENAME", "Rename Folder",
                     std::string(NAME) + "?FolderRename" + suffix, action,
                     nullptr, true);
    add_option_entry(inst, array, "MENU_ID_FOLDER_DELETE", "Delete Folder",
                     std::string(NAME) + "?FolderDelete" + suffix, action,
                     nullptr, true);

    return;
  }
  case FolderMenuStep::Drop:
    return;
  case FolderMenuStep::None:
    break;
  }

  createJson_orig(inst, array, id, label, actionUrl, actionId, messageId,
                  subMenu, enable);

  /* "Check for Update" is in the menu of every game: our entry follows it */
  if (id_string == "MENU_ID_CHECK_PATCH" && !title.empty() &&
      home_folders_active()) {
    for (const FolderOption &option : folder_options(title))
      add_option_entry(inst, array_root.get(), option.id.c_str(), option.label,
                       option.url,
                       reinterpret_cast<MonoString *>(action_root.get()),
                       sub_root.get(), true);
  }
}
