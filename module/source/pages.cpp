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
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "xml.h"

#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "nav_patch.h"
#include "pages.h"
#include "shellui_hooks.h"
#include "utilities.h"

/* the page to serve in place of the debug settings, empty for none */
static std::string folder_page;

std::string open_page;
std::string pending_focus;
std::map<std::string, std::string> served_page_xml;

bool our_page_open() { return !open_page.empty(); }

MonoClass *settings_class(const char *name) {
  static MonoImage *leg_img = nullptr;

  if (!leg_img) {
    MonoAssembly *assembly = mono_domain_assembly_open(Root_Domain, legacy_dec);

    if (!assembly)
      return nullptr;

    leg_img = mono_assembly_get_image(assembly);
  }

  if (!leg_img)
    return nullptr;

  return mono_class_from_name(leg_img, UI3_dec, name);
}

static bool resource_is(const std::string &name, const char *full) {
  if (name == full)
    return true;

  std::string_view want(full);
  size_t dot = want.rfind('.');

  if (dot == std::string_view::npos || !dot)
    return false;

  size_t at = want.rfind('.', dot - 1);

  if (at == std::string_view::npos)
    return false;

  return name.ends_with(want.substr(at));
}

static int folder_sort_slot(const std::string &resource) {
  const std::string mark = std::string(".") + kFolderSortFile;
  size_t at = resource.rfind(mark);

  if (at == std::string::npos || !resource.ends_with(".xml"))
    return -1;

  std::string digits = resource.substr(at + mark.size());

  digits.resize(digits.size() - 4);

  if (digits.empty() || !std::all_of(digits.begin(), digits.end(), ::isdigit))
    return -1;

  return std::atoi(digits.c_str());
}

static void set_root_list_id(std::string &xml, const char *root_id) {
  size_t list = xml.find("<setting_list ");

  if (list == std::string::npos)
    return;

  size_t open = xml.find("id=\"", list);

  if (open == std::string::npos)
    return;

  open += 4;

  size_t close = xml.find('"', open);

  if (close == std::string::npos)
    return;

  xml.replace(open, close - open, root_id);
}

/* The settings screen asks for its pages by resource name. Ours are handed
 * out here; every other name goes to the system untouched. */
uint64_t manifest_stream_detour(uint64_t Instance, MonoString *FileName) {
  const std::string name = Mono_to_String(FileName);
  const int slot = folder_sort_slot(name);
  const bool entry = !folder_page.empty() && resource_is(name, debug_settings_xml);
  std::string xml;

  if (slot >= 0) {
    folder_draft_begin(slot);
    xml = folder_sort_xml();
    open_page = kFolderSortKey;
  } else if (entry && folder_page == kFolderPickPage) {
    xml = folder_pick_xml();
    open_page = kFolderPickPage;
  } else if (entry && folder_page == kFolderEditPage) {
    xml = folder_sort_xml();
    open_page = kFolderSortKey;
  }

  if (xml.empty()) {
    /* pages load pictures and other files too: only a page ends ours */
    if (name.ends_with(".xml"))
      open_page.clear();

    return GetManifestResourceStream_orig(Instance, FileName);
  }

  if (entry)
    set_root_list_id(xml, "id_debug_settings");

  if (!MemoryStream_IO)
    if (MonoImage *corlib = mono_get_corlib())
      MemoryStream_IO = mono_class_from_name(corlib, "System.IO", "MemoryStream");

  if (!MemoryStream_IO)
    return GetManifestResourceStream_orig(Instance, FileName);

  served_page_xml[open_page] = xml;

  MonoObject *stream = new_mono_xml_from_string(xml);

  return stream ? (uint64_t)stream
                : GetManifestResourceStream_orig(Instance, FileName);
}

/* Our pages use the slot of the debug settings page. It is only allowed while
 * one of ours is being opened; otherwise the system's own answer stands. */
int sbl_debug_menu_detour() {
  return folder_page.empty() ? SblAllowDebugMenu_orig() : 1;
}

int sbl_minimum_debug_menu_detour() {
  return folder_page.empty() ? SblAllowMinimumDebugMenu_orig() : 1;
}

MonoObject *current_setting_page() {
  MonoClass *klass = settings_class("UIManager");

  if (!klass)
    return nullptr;

  MonoObject *manager = Get_Property<MonoObject *>(klass, nullptr, "Instance");

  if (!manager)
    return nullptr;

  return Get_Property<MonoObject *>(klass, manager, "CurrentScene");
}

const char *debug_settings_boot_uri() {
  if (post_11xx)
    return "pssettings:play?function=debug_settings_old";

  return "pssettings:play?mode=settings&function=debug_settings";
}

bool settings_page_open() {
  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;

  if (!manager)
    return false;

  return get_property_object(klass, manager, "CurrentScene") != nullptr;
}

bool close_settings_page() {
  MonoClass *klass = settings_class("UIManager");
  MonoObject *manager =
      klass ? Get_Property<MonoObject *>(klass, nullptr, "Instance") : nullptr;
  MonoMethod *pop = klass ? find_method(klass, "Pop", 1) : nullptr;
  int animation = 0, ok = 0;
  void *args[] = {&animation};

  if (manager && pop)
    invoke_managed(pop, manager, args, &ok);

  return ok;
}

static void open_folder_page(const char *page) {
  if (!boot_available())
    return;

  folder_page = page;

  const char *redirect = debug_settings_boot_uri();
  MonoRoot uri(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, redirect)));
  MonoRoot none(
      reinterpret_cast<MonoObject *>(mono_string_new(Root_Domain, "")));

  if (uri.get() && none.get())
    boot_uri(reinterpret_cast<MonoString *>(uri.get()), 0,
             reinterpret_cast<MonoString *>(none.get()));
}

void close_running_app() {
  const int app = is_app_running() ? sceSystemServiceGetAppIdOfRunningBigApp() : -1;

  if (app <= 0 || !sceLncUtilKillApp) {
    hen_log(WARN, "[Folders] There is no running app to close");
    return;
  }

  hen_log(INFO, "[Folders] Closing app 0x%x: 0x%08x", (unsigned)app,
          (unsigned)sceLncUtilKillApp((uint32_t)app));
}

static bool route_boot(MonoString *uri, int opt,
                       MonoString *titleIdForBootAction) {
  if (uri && Mono_to_String(uri).find("nexhenClose=1") != std::string::npos) {
    close_running_app();
    return true;
  }

  switch (uri ? handle_folder_uri(Mono_to_String(uri)) : FolderUri::NotOurs) {
  case FolderUri::Done:
    return true;
  case FolderUri::OpenRename:
    return true;
  case FolderUri::OpenPick:
    open_folder_page(kFolderPickPage);
    return true;
  case FolderUri::OpenEdit:
    open_folder_page(kFolderEditPage);
    return true;
  case FolderUri::NotOurs:
    break;
  }

  /* any other link: the next settings page is the system's own */
  folder_page.clear();

  return boot_uri(uri, opt, titleIdForBootAction);
}

bool boot_helper_detour(MonoString *uri, int opt,
                        MonoString *titleIdForBootAction) {
  return route_boot(uri, opt, titleIdForBootAction);
}

bool boot_helper_old_detour(MonoString *uri, int opt) {
  return route_boot(uri, opt, nullptr);
}

MonoString *cxml_uri_detour(MonoObject *Instance, MonoString *uri) {
  if (!uri)
    return CxmlUri_orig(Instance, uri);

  std::string value = Mono_to_String(uri);

  if (value.rfind("//", 0) != 0)
    return CxmlUri_orig(Instance, uri);

  std::string path;

  for (size_t i = 0; i < value.size(); ++i) {
    path += value[i];

    if (value[i] == '/' && i + 1 < value.size() && value[i + 1] == '/')
      ++i;
  }

  return mono_string_new(Root_Domain, path.c_str());
}

static std::string focused_item_id() {
  MonoClass *klass = settings_class("UIManager");

  if (!klass)
    return std::string();

  MonoObject *manager = Get_Property<MonoObject *>(klass, nullptr, "Instance");

  if (!manager)
    return std::string();

  MonoClass *focused_class =
      find_method_class(manager, "GetFocusedMenuItem", 0);

  if (!focused_class)
    return std::string();

  MonoObject *focused = Invoke<MonoObject *>(pui_img, focused_class, manager,
                                             "GetFocusedMenuItem");

  return focused ? get_property_value(focused, "Id") : std::string();
}

int on_press_detour(MonoObject *Instance, MonoObject *element, MonoObject *e) {
  if (Instance && element && our_page_open()) {
    const std::string id = lower_text(get_property_value(element, "Id"));

    if (id == std::string(kFolderPickPrefix) + "new") {
      pick_new_folder();
    } else if (id.starts_with(kFolderSlotPrefix)) {
      const bool editing = folder_draft().edit;

      if (folder_draft_commit())
        close_folder_pages(editing ? 1 : 2);
    }
  }

  return OnPress_orig(Instance, element, e);
}

int on_pre_create_detour(MonoObject *Instance, MonoObject *element) {
  if (Instance && element &&
      lower_text(get_property_value(element, "Id")) == "_footer") {
    if (our_page_open())
      spawn_hint_strip(Instance);
    else
      drop_hint_strip();
  }

  return OnPreCreate_orig(Instance, element);
}

static bool move_focused_folder_game(MonoObject *page, int delta) {
  const std::string id = focused_item_id();

  if (!id.starts_with(kFolderSlotPrefix))
    return false;

  int target = folder_draft_swap(
      (int)std::strtoul(id.c_str() + strlen(kFolderSlotPrefix), nullptr, 10),
      delta);

  if (target < 0)
    return false;

  pending_focus = kFolderSlotPrefix + std::to_string(target);
  queue_page_refresh(page, kFolderSortKey);

  return true;
}

/* L1 and R1 move the focused game while a folder is being sorted */
void run_page_buttons() {
  if (refresh_manager || open_page != kFolderSortKey || !settings_page_open())
    return;

  const int down = read_pad_buttons_down();

  if (down & (kPadL1 | kPadR1))
    if (MonoObject *page = current_setting_page())
      move_focused_folder_game(page, (down & kPadL1) ? -1 : 1);
}
