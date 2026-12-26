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


struct MonoImage;
struct MonoObject;

#define HOMEUI_TITLE_ID "NPXS40002"
#define LIBRARY_TITLE_ID "NPXS40071"

bool resolve_app_reload(MonoImage *react_common);
void queue_app_reload(const char *title_id);
void run_pending_app_reloads();

