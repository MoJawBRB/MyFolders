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
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "shellui_hooks.h"
#include "utilities.h"

bool pre_4xx = false;
bool post_11xx = false;
std::atomic<bool> home_ready{false};

/* This program lives inside the console's home screen process. It must never
 * return: leaving main would end the home screen with it. */
[[noreturn]] static void stay() {
  for (;;)
    sleep(1);
}

[[noreturn]] static void give_up(const char *why) {
  hen_log(ERROR, "[ShellUI] %s. Taking every hook out again", why);
  restore_hooks();
  touch_file(SHELLUI_FAILED_MARKER);
  stay();
}

static bool home_scene_exists() {
  MonoClass *manager = mono_class_from_name(
      AppSystem_img, "Sce.Vsh.ShellUI.AppSystem", "LayerManager");
  MonoMethod *find =
      manager ? mono_class_get_method_from_name(manager,
                                                "FindContainerSceneByPath", 1)
              : nullptr;

  if (!find)
    return false;

  void *args[] = {mono_string_new(mono_domain_get(), "Game")};
  MonoObject *exception = nullptr;
  MonoObject *scene = mono_runtime_invoke(find, nullptr, args, &exception);

  return scene && !exception;
}

int main() {
  hen_tmp_prepare();
  kill_threads();
  register_thread(pthread_self());
  restore_hooks();

  uint8_t probe[0x100];

  has_hv_bypass = (sceKernelMprotect(probe, sizeof(probe), PROT_RWX) == 0);

  OrbisKernelSwVersion sw{};

  sceKernelGetProsperoSystemSwVersion(&sw);

  pre_4xx = (sw.version < 0x4000042);
  post_11xx = (sw.version >= 0x11000000);
  hen_log(INFO, "[ShellUI] MyFolders %s, firmware 0x%08x, HV bypass %s",
          version_name, sw.version, has_hv_bypass ? "yes" : "no");

  Root_Domain = mono_get_root_domain();

  if (!Root_Domain)
    give_up("No Mono runtime");

  mono_thread_attach(Root_Domain);

  if (!detour_mono_methods())
    give_up("This firmware's home screen is different from what is expected");

  /* the home screen is reloaded once, when it is really there */
  int waited = 0;

  while (!home_scene_exists() && waited++ < 30)
    sleep(1);

  hen_log(INFO, "[ShellUI] Home scene %s after %d s",
          waited < 30 ? "found" : "not found", waited);
  home_ready = true;

  touch_file(SHELLUI_READY_MARKER);
  hen_log(PASS, "[ShellUI] Ready, hooks installed");
  unload_previous_images();
  stay();
}
