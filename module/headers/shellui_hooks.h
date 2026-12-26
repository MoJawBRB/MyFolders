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

#pragma once



inline uint64_t (*GetManifestResourceStream_orig)(
    uint64_t inst, MonoString *FileName) = nullptr;
uint64_t manifest_stream_detour(uint64_t inst, MonoString *FileName);

const char *debug_settings_boot_uri();

inline bool (*bootHelper_orig)(MonoString *uri, int opt,
                               MonoString *titleIdForBootAction) = nullptr;

bool boot_helper_detour(MonoString *uri, int opt,
                        MonoString *titleIdForBootAction);

inline bool (*bootHelperOld_orig)(MonoString *uri, int opt) = nullptr;

bool boot_helper_old_detour(MonoString *uri, int opt);

inline bool boot_available() { return bootHelper_orig || bootHelperOld_orig; }

inline bool boot_uri(MonoString *uri, int opt, MonoString *title) {
  if (bootHelper_orig)
    return bootHelper_orig(uri, opt, title);

  return bootHelperOld_orig && bootHelperOld_orig(uri, opt);
}

inline void (*createJson_orig)(MonoObject *, MonoObject *array, MonoString *id,
                               MonoString *label, MonoString *actionUrl,
                               MonoString *actionId, MonoString *messageId,
                               MonoObject *subMenu, bool enable) = nullptr;

void create_json_detour(MonoObject *inst, MonoObject *array, MonoString *id,
                        MonoString *label, MonoString *actionUrl,
                        MonoString *actionId, MonoString *messageId,
                        MonoObject *subMenu, bool enable);

inline int (*OnPress_orig)(MonoObject *Instance, MonoObject *element,
                           MonoObject *e) = nullptr;
int on_press_detour(MonoObject *Instance, MonoObject *element, MonoObject *e);

inline int (*OnPreCreate_orig)(MonoObject *Instance,
                               MonoObject *element) = nullptr;
int on_pre_create_detour(MonoObject *Instance, MonoObject *element);

inline MonoString *(*CxmlUri_orig)(MonoObject *Instance,
                                   MonoString *uri) = nullptr;
MonoString *cxml_uri_detour(MonoObject *Instance, MonoString *uri);

extern bool pre_4xx;
extern bool post_11xx;

/* true once the home screen is up and its apps may be reloaded */
extern std::atomic<bool> home_ready;

void close_running_app();
inline int (*SblAllowDebugMenu_orig)() = nullptr;
inline int (*SblAllowMinimumDebugMenu_orig)() = nullptr;
int sbl_debug_menu_detour();
int sbl_minimum_debug_menu_detour();
inline void (*OnRender_orig)(MonoObject *instance) = nullptr;
void on_render_detour(MonoObject *instance);

