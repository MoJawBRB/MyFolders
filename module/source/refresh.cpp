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

uint32_t refresh_manager = 0;
static std::string refresh_page;
static bool refresh_popped = false;
static int refresh_delay = 0;

/* The only page that is rebuilt while it is open is the one that sorts the
 * games of a folder. */
static std::string sort_file() {
  return kFolderSortFile + std::to_string(folder_draft().slot) + ".xml";
}

extern std::map<std::string, std::string> served_page_xml;

void queue_page_refresh(MonoObject *element, const char *page) {
  MonoClass *klass = find_property_class(element, "UIManager");

  if (!klass)
    return;

  MonoObject *manager = Get_Property<MonoObject *>(klass, element, "UIManager");

  if (!manager)
    return;

  if (refresh_manager)
    mono_gchandle_free(refresh_manager);

  refresh_manager = mono_gchandle_new(manager, 1);
  refresh_page = page;
  refresh_popped = false;
  refresh_delay = kRefreshQueueDelay;
}

static void end_page_refresh() {
  if (refresh_manager)
    mono_gchandle_free(refresh_manager);

  refresh_manager = 0;
  refresh_page.clear();
  refresh_popped = false;
  refresh_delay = 0;
}

struct PageRow {
  std::string tag;
  std::string id;
  std::map<std::string, std::string> attrs;
};

static bool parse_page_rows(const std::string &xml, std::vector<PageRow> &rows,
                            std::string *title = nullptr) {
  if (xml.empty())
    return false;

  XMLDocument doc;

  if (doc.Parse(xml.c_str(), xml.size()) != XML_SUCCESS)
    return false;

  XMLElement *root = doc.FirstChildElement("system_settings");

  if (!root)
    return false;

  XMLElement *list = root->FirstChildElement("setting_list");

  if (!list)
    return false;

  if (title)
    if (const char *text = list->Attribute("title"))
      *title = text;

  for (XMLElement *e = list->FirstChildElement(); e;
       e = e->NextSiblingElement()) {
    const char *id = e->Attribute("id");

    if (!id)
      continue;

    PageRow row;

    row.tag = e->Name();
    row.id = id;

    for (const XMLAttribute *a = e->FirstAttribute(); a; a = a->Next())
      row.attrs[a->Name()] = a->Value();

    rows.push_back(row);
  }

  return true;
}

static MonoClass *element_data_class(const std::string &tag) {
  const char *name = nullptr;

  if (tag == "toggle_switch")
    name = "ToggleSwitchElementData";
  else if (tag == "label")
    name = "LabelElementData";
  else if (tag == "link")
    name = "LinkElementData";
  else if (tag == "button")
    name = "ButtonElementData";
  else
    return nullptr;

  return settings_class(name);
}

static void apply_row_attrs(MonoClass *klass, MonoObject *data,
                            const PageRow &row) {
  struct Mapping {
    const char *attr;
    const char *property;
  };

  static const Mapping mappings[] = {{"id", "Id"},
                                     {"title", "Title"},
                                     {"second_title", "SecondTitle"},
                                     {"third_title", "ThirdTitle"},
                                     {"icon", "Icon"},
                                     {"description", "Description"},
                                     {"file", "File"},
                                     {"target_id", "TargetId"},
                                     {"confirm", "Confirm"}};

  for (const Mapping &mapping : mappings) {
    auto found = row.attrs.find(mapping.attr);

    if (found == row.attrs.end())
      continue;

    Set_Property(klass, data, mapping.property,
                 mono_string_new(Root_Domain, found->second.c_str()));
  }
}

static MonoObject *make_element_data(const PageRow &row) {
  MonoClass *klass = element_data_class(row.tag);

  if (!klass)
    return nullptr;

  MonoObject *data = new_object(klass);

  if (!data)
    return nullptr;

  mono_runtime_object_init(data);
  apply_row_attrs(klass, data, row);

  return data;
}

static void update_live_row(MonoObject *manager, const PageRow &row) {
  MonoClass *get = find_method_class(manager, "GetElement", 1);

  if (!get)
    return;

  MonoObject *element =
      Invoke<MonoObject *>(pui_img, get, manager, "GetElement",
                           mono_string_new(Root_Domain, row.id.c_str()));

  if (!element)
    return;

  MonoClass *element_class = find_property_class(element, "Data");

  if (!element_class)
    return;

  MonoObject *data = Get_Property<MonoObject *>(element_class, element, "Data");

  if (!data)
    return;

  apply_row_attrs(mono_object_get_class(data), data, row);

  if (MonoClass *reset = find_method_class(manager, "ResetMenuItem", 1))
    Invoke<void>(pui_img, reset, manager, "ResetMenuItem",
                 mono_string_new(Root_Domain, row.id.c_str()));
}

static const PageRow *find_row(const std::vector<PageRow> &rows,
                               const PageRow &want) {
  for (const PageRow &row : rows)
    if (row.id == want.id && row.tag == want.tag)
      return &row;

  return nullptr;
}

static void retitle_page(MonoObject *manager, const std::string &title) {
  MonoClass *manager_class = find_property_class(manager, "CurrentScene");

  if (title.empty() || !manager_class)
    return;

  MonoObject *page =
      Get_Property<MonoObject *>(manager_class, manager, "CurrentScene");

  MonoClass *klass = find_property_class(page, "Title");

  if (!klass)
    return;

  Set_Property(klass, page, "Title",
               mono_string_new(Root_Domain, title.c_str()));

  if (MonoClass *reset = find_method_class(page, "ResetHeader", 0))
    Invoke<void>(pui_img, reset, page, "ResetHeader");
}

static bool refresh_rows_in_place(MonoObject *manager,
                                  const std::string &page) {
  std::vector<PageRow> old_rows;
  std::vector<PageRow> new_rows;
  std::string fresh;
  std::string old_title;
  std::string new_title;

  auto served = served_page_xml.find(page);

  if (served == served_page_xml.end() ||
      !parse_page_rows(served->second, old_rows, &old_title))
    return false;

  fresh = folder_sort_xml();

  if (!parse_page_rows(fresh, new_rows, &new_title))
    return false;

  if (new_title != old_title)
    retitle_page(manager, new_title);

  MonoClass *remove = find_method_class(manager, "RemoveMenuItem", 1);
  MonoClass *add = find_method_class(manager, "AddMenuItem", 2);

  if (!remove || !add)
    return false;

  for (const PageRow &row : old_rows)
    if (!find_row(new_rows, row))
      Invoke<void>(pui_img, remove, manager, "RemoveMenuItem",
                   mono_string_new(Root_Domain, row.id.c_str()));

  std::string previous;
  std::string first_kept;

  for (const PageRow &row : new_rows)
    if (find_row(old_rows, row)) {
      first_kept = row.id;
      break;
    }

  MonoClass *insert = find_method_class(manager, "InsertMenuItem", 2);

  for (const PageRow &row : new_rows) {
    const PageRow *before = find_row(old_rows, row);

    if (before) {
      if (before->attrs != row.attrs)
        update_live_row(manager, row);
    } else if (MonoObject *data = make_element_data(row)) {
      if (previous.empty() && !first_kept.empty() && insert)
        Invoke<void>(pui_img, insert, manager, "InsertMenuItem", data,
                     mono_string_new(Root_Domain, first_kept.c_str()));
      else
        Invoke<void>(pui_img, add, manager, "AddMenuItem", data,
                     mono_string_new(Root_Domain, previous.c_str()));
    }

    previous = row.id;
  }

  served_page_xml[page] = fresh;

  if (!pending_focus.empty()) {
    if (MonoClass *focus = find_method_class(manager, "FocusTo", 1))
      Invoke<void>(pui_img, focus, manager, "FocusTo",
                   mono_string_new(Root_Domain, pending_focus.c_str()));

    pending_focus.clear();
  }

  return true;
}

void run_pending_page_refresh() {
  if (!refresh_manager)
    return;

  if (refresh_delay > 0) {
    refresh_delay--;
    return;
  }

  MonoObject *manager = mono_gchandle_get_target(refresh_manager);

  if (!manager || refresh_page != kFolderSortKey) {
    hen_log(WARN, "[Refresh] Dropped the refresh of %s: %s",
            refresh_page.c_str(),
            manager ? "no resource for that page" : "the UI manager is gone");
    end_page_refresh();
    return;
  }

  if (refresh_rows_in_place(manager, refresh_page)) {
    end_page_refresh();
    return;
  }

  hen_log(WARN, "[Refresh] Could not rebuild %s in place, re-pushing",
          refresh_page.c_str());

  if (!refresh_popped) {
    if (MonoClass *pop = find_method_class(manager, "Pop", 1))
      Invoke<void>(pui_img, pop, manager, "Pop", (int)kTransitionFade);

    refresh_popped = true;
    refresh_delay = kRefreshPushDelay;

    return;
  }

  MonoClass *push = find_method_class(manager, "Push", 3);

  if (!push) {
    hen_log(FAIL, "[Refresh] No Push(resource, root, anim) on the UI manager");
    end_page_refresh();
    return;
  }

  Invoke<void>(pui_img, push, manager, "Push",
               mono_string_new(Root_Domain, sort_file().c_str()),
               mono_string_new(Root_Domain, kFolderSortPage), (int)kTransitionFade);

  end_page_refresh();
}
