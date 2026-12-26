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

#pragma once

#include <sys/stat.h>

#define NAME "MyFolders"

#define NAME_SYM NAME ""

#define DATA_DIR "/user/data/"

#define TOOLBOX_TITLE "★ " NAME_SYM " Toolbox"

#define SYSTEM_TMP "/system_tmp/"
#define SYS_TMP SYSTEM_TMP NAME "/"
#define PAYLOAD_TMP SYS_TMP "payloads/"

static inline void hen_tmp_prepare() {
  mkdir(SYS_TMP, 0777);
  chmod(SYS_TMP, 0777);
  mkdir(PAYLOAD_TMP, 0777);
  chmod(PAYLOAD_TMP, 0777);
}

#define HEN_DIRECTORY DATA_DIR "myfolders/"

#define ASSETS_DIR HEN_DIRECTORY "assets/"
#define ICONS_DIR ASSETS_DIR "icons/"

#define SHELLUI_READY_MARKER SYS_TMP "shellui_ready"
#define SHELLUI_FAILED_MARKER SYS_TMP "shellui_failed"

#define THREAD_REGISTRY SYS_TMP "shellui.threads"

#define HOME_FOLDERS_FILE HEN_DIRECTORY "folders.json"

#define HOMEUI_NAV_ICON_DIR "/system_ex/vsh_asset/"
#define HOMEUI_NAV_ICON_FILE NAME "ic.png"

