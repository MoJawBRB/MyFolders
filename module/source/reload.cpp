/*
Copyright (C) 2025 etaHEN / LightningMods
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

// Ported from etaHEN's shellui/src/homeui_nav_patch.cpp.

#include "globals.h"
#include "log.h"
#include "system_includes.h"

#include "defs.h"
#include "funcs.h"
#include "nav_patch.h"
#include "shellui_hooks.h"
#include "utilities.h"


namespace {
std::atomic<const char *> g_reload_queue[4];
void (*g_reload_app)(MonoString *title_id) = nullptr;
}

bool resolve_app_reload(MonoImage *react_common) {
  uint64_t addr =
      get_address_of_method(react_common, "ReactNative.Vsh.Common",
                            "ReactApplicationSceneManager", "ReloadApp", 1);

  if (!addr) {
    hen_log(WARN, "[RNPS] ReloadApp not found, patches wait for each app's "
                  "next reload");
    return false;
  }

  g_reload_app = (void (*)(MonoString *))addr;

  return true;
}

void queue_app_reload(const char *title_id) {
  for (auto &slot : g_reload_queue) {
    const char *queued = slot.load();

    if (queued && strcmp(queued, title_id) == 0)
      return;
  }

  for (auto &slot : g_reload_queue) {
    const char *empty = nullptr;

    if (slot.compare_exchange_strong(empty, title_id)) {
      return;
    }
  }

  hen_log(WARN, "[RNPS] Reload queue full, dropping %s", title_id);
}

void run_pending_app_reloads() {
  for (auto &slot : g_reload_queue) {
    if (!slot.load(std::memory_order_relaxed))
      continue;

    const char *title_id = slot.exchange(nullptr);

    if (!title_id || !g_reload_app)
      continue;

    MonoString *id = mono_string_new(Root_Domain, title_id);

    if (!id) {
      hen_log(ERROR,
              "[RNPS] Could not allocate the %s title id, not "
              "reloading",
              title_id);
      continue;
    }

    g_reload_app(id);
  }
}

