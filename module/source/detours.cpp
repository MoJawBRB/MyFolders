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


#include "log.h"
#include "system.h"
#include "system_includes.h"

#include "core.h"
#include "defs.h"
#include "folders.h"
#include "funcs.h"
#include "nav_patch.h"
#include "shellui_hooks.h"
#include "utilities.h"

static inline bool require_image(const char *name, MonoImage **out) {
  *out = get_dll_image(name);

  if (!*out) {
    hen_log(ERROR, "[Mono] Failed to get image: %s", name);
    return false;
  }

  return true;
}

struct ImageReq {
  const char *name;
  MonoImage **out;
};

template <typename T>
static bool detour_mono_method(MonoImage *image, const char *namesp,
                               const char *klass, const char *method,
                               int param_count, T &original, void *hook) {
  uint64_t addr =
      get_address_of_method(image, namesp, klass, method, param_count);

  if (!addr) {
    hen_log(ERROR, "[Mono] Method not found: %s.%s::%s", namesp, klass, method);
    return false;
  }

  void *tramp = detour_function(addr, hook);

  if (!tramp) {
    hen_log(ERROR, "[Mono] Detour failed: %s.%s::%s", namesp, klass, method);
    return false;
  }

  original = reinterpret_cast<T>(tramp);

  return true;
}

bool detour_mono_methods() {
  MonoImage *leg_img = nullptr;
  MonoImage *mscorelib_image = nullptr;
  MonoImage *REACTPUI_img = nullptr;
  MonoImage *react_common_img = nullptr;
  MonoImage *shell_app_img = nullptr;

  ImageReq images[] = {
      {legacy_dec, &leg_img},
      {mscorlib_dll, &mscorelib_image},
      {reactpui_dll, &REACTPUI_img},
      {appsystem_dll, &AppSystem_img},
      {"ReactNative.Vsh.Common.dll", &react_common_img},
      {"Sce.Vsh.ShellUI.ReactNativeShellApp.dll", &shell_app_img},
      {"Sce.PlayStation.PUI.dll", &pui_img},
  };

  for (const auto &img : images)
    if (!require_image(img.name, img.out))
      return false;

  /* Everything a folder can't do without comes first. If one of these can't be
   * hooked, the caller takes the others out again and nothing is changed. */
  if (!detour_mono_method(pui_img, "Sce.PlayStation.PUI", "Application",
                          "Update", 0, OnRender_orig,
                          (void *)&on_render_detour))
    return false;

  if (!detour_mono_method(AppSystem_img, appsystem_namespace, boot_helper,
                          boot_method, 3, bootHelper_orig,
                          (void *)&boot_helper_detour) &&
      !detour_mono_method(AppSystem_img, appsystem_namespace, boot_helper,
                          boot_method, 2, bootHelperOld_orig,
                          (void *)&boot_helper_old_detour))
    return false;

  if (!detour_mono_method(shell_app_img, "ReactNative.Modules.ShellUI.HomeUI",
                          "OptionMenu", "createJson", 8, createJson_orig,
                          (void *)&create_json_detour))
    return false;

  const char *assembly_class = pre_4xx ? "Assembly" : RuntimeAssembly_dec;

  if (!detour_mono_method(mscorelib_image, sys_reflection_dec, assembly_class,
                          GetManifestResourceStream_dec, 1,
                          GetManifestResourceStream_orig,
                          (void *)&manifest_stream_detour) ||
      !detour_mono_method(leg_img, UI3_dec, SettingsPage_dec, onpressed_method,
                          2, OnPress_orig, (void *)&on_press_detour) ||
      !detour_mono_method(leg_img, UI3_dec, SettingsPage_dec, oncreating_method,
                          1, OnPreCreate_orig, (void *)&on_pre_create_detour))
    return false;

  if (!detour_mono_method(leg_img, UI3_dec, SettingsPlugin_dec, cxml_dec, 1,
                          CxmlUri_orig, (void *)&cxml_uri_detour))
    hen_log(WARN, "[Folders] No icon resolver hook, so no icons on the pages");

  const char *sbl = "Sce.Vsh.ShellUI.Settings.Sbl";

  if (!detour_mono_method(leg_img, sbl, "SblWrapper",
                          "SblRcMgrIsAllowDebugMenuForSettings", 0,
                          SblAllowDebugMenu_orig,
                          (void *)&sbl_debug_menu_detour) ||
      !detour_mono_method(leg_img, sbl, "SblWrapper",
                          "SblRcMgrIsAllowMinimumDebugMenuForSettings", 0,
                          SblAllowMinimumDebugMenu_orig,
                          (void *)&sbl_minimum_debug_menu_detour))
    hen_log(WARN, "[Folders] A settings gate is missing: the folder pages need "
                  "Debug Settings to be enabled");

  if (!hook_rn_scripts(REACTPUI_img)) {
    hen_log(FAIL, "[Folders] No RunScript hook, so no home screen folders");
    return false;
  }

  if (resolve_app_reload(react_common_img) && !rn_scripts_adopted())
    queue_app_reload(HOMEUI_TITLE_ID);

  return true;
}
