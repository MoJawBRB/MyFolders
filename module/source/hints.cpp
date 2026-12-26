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

static std::vector<uint32_t> hint_widgets;
static uint32_t hint_right = 0;
static float hint_right_width = 0.0f;
static int hint_right_checks = 0;

struct HintItem {
  int guide_type;
  const char *text;
};

void drop_hint_strip() {
  for (uint32_t handle : hint_widgets) {
    if (!handle)
      continue;

    if (MonoObject *w = mono_gchandle_get_target(handle)) {
      if (MonoClass *klass = find_method_class(w, "RemoveFromParent", 0))
        Invoke<void>(pui_img, klass, w, "RemoveFromParent");
    }

    mono_gchandle_free(handle);
  }

  hint_widgets.clear();

  if (hint_right)
    mono_gchandle_free(hint_right);

  hint_right = 0;
  hint_right_width = 0.0f;
  hint_right_checks = 0;
}

static MonoObject *build_hint_guide(MonoObject *root, const char *name,
                                    const HintItem *items, size_t count,
                                    float x) {
  MonoObject *guide = create_key_guide(name, x, kHintTop, kHintWidth);

  if (!guide)
    return nullptr;

  size_t added = 0;

  for (size_t i = 0; i < count; i++)
    if (key_guide_add(guide, items[i].guide_type, items[i].text))
      added++;

  if (added != count || key_guide_count(guide) != (int)count) {
    hen_log(WARN, "[Footer] %s took %lu of %lu hints, not showing it", name,
            (unsigned long)added, (unsigned long)count);
    return nullptr;
  }

  widget_append_child(root, guide);
  scale_widget(guide, kHintScale);
  key_guide_show(guide);
  hint_widgets.push_back(mono_gchandle_new(guide, 1));

  return guide;
}

void spawn_hint_strip(MonoObject *page) {
  MonoClass *scene_class = find_property_class(page, "RootWidget");

  if (!scene_class)
    return;

  MonoObject *root =
      Get_Property<MonoObject *>(scene_class, page, "RootWidget");

  if (!root)
    return;

  if (MonoClass *finder = find_method_class(root, "FindChildByName", 1))
    if (Invoke<MonoObject *>(pui_img, finder, root, "FindChildByName",
                             mono_string_new(Root_Domain, kHintName)))
      return;

  static const HintItem select[] = {{kGuideEnter, "Select"},
                                    {kGuideBack, "Back"}};
  static const HintItem confirm[] = {{kGuideEnter, "Confirm"},
                                     {kGuideBack, "Back"}};
  static const HintItem right[] = {{kGuideL1, "Move Up"},
                                   {kGuideR1, "Move Down"}};
  const bool sorting = open_page == kFolderSortKey;

  build_hint_guide(root, kHintName, sorting ? confirm : select, 2, kHintLeft);

  if (!sorting)
    return;

  MonoObject *guide = build_hint_guide(root, kHintRightName, right,
                                       ARRAY_COUNT(right), kHintRightStart);

  if (!guide)
    return;

  if (hint_right)
    mono_gchandle_free(hint_right);

  hint_right = mono_gchandle_new(guide, 1);
  hint_right_width = 0.0f;
  hint_right_checks = kHintRightSettle;
}

void align_right_hints() {
  if (!hint_right || hint_right_checks <= 0)
    return;

  hint_right_checks--;

  MonoObject *guide = mono_gchandle_get_target(hint_right);

  if (!guide) {
    mono_gchandle_free(hint_right);
    hint_right = 0;
    return;
  }

  MonoClass *klass = find_property_class(guide, "Width");

  if (!klass)
    return;

  float width = Get_Property<float>(klass, guide, "Width");
  float change = width - hint_right_width;

  if (width <= 1.0f || (change < 0.5f && change > -0.5f))
    return;

  float x = kHintRightEdge - width * kHintScale;

  hint_right_width = width;
  Set_Property(klass, guide, "X", x);
}
