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

/* Runs once per frame on the home screen's own thread. */
void on_render_detour(MonoObject *Instance) {
  if (!OnRender_orig)
    return;

  run_pending_folder_edit();
  align_right_hints();
  run_page_buttons();
  run_pending_page_refresh();

  if (home_ready)
    run_pending_app_reloads();

  OnRender_orig(Instance);
}
