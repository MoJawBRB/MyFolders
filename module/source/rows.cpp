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

namespace {
constexpr const char *kSettingsPlugin = "debug_settings_plugin";

std::string icon_path(const char *name) {
  return doubled_slashes(std::string(ICONS_DIR "icon_") + name + ".png");
}
}

std::string doubled_slashes(const std::string &path) {
  std::string doubled;

  for (char c : path) {
    doubled += c;

    if (c == '/')
      doubled += '/';
  }

  return doubled;
}

XMLElement *add_row(XMLDocument &doc, XMLElement *list, const char *tag,
                    const std::string &id, const std::string &title,
                    const std::string &second_title, const char *icon) {
  XMLElement *row = doc.NewElement(tag);

  row->SetAttribute("id", id.c_str());
  row->SetAttribute("title", title.c_str());

  if (!second_title.empty())
    row->SetAttribute("second_title", second_title.c_str());

  if (icon)
    row->SetAttribute("icon", icon_path(icon).c_str());

  list->InsertEndChild(row);

  return row;
}

void add_label(XMLDocument &doc, XMLElement *list, const char *id,
               const std::string &title, bool centered) {
  XMLElement *label = add_row(doc, list, "label", id, title, "", nullptr);

  if (centered)
    label->SetAttribute("style", "center");
}

XMLElement *begin_settings_doc(XMLDocument &doc, const char *id,
                               const std::string &title) {
  doc.InsertFirstChild(doc.NewDeclaration());

  XMLElement *root = doc.NewElement("system_settings");

  root->SetAttribute("version", "1.0");
  root->SetAttribute("plugin", kSettingsPlugin);
  doc.InsertEndChild(root);

  XMLElement *list = doc.NewElement("setting_list");

  list->SetAttribute("id", id);
  list->SetAttribute("title", title.c_str());
  root->InsertEndChild(list);

  return list;
}

std::string print_settings_doc(XMLDocument &doc) {
  XMLPrinter printer;

  doc.Print(&printer);

  return printer.CStr();
}
