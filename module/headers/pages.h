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

#include "xml.h"

struct MonoObject;

constexpr int kTransitionFade = 1;
constexpr int kRefreshPushDelay = 24;
constexpr int kRefreshQueueDelay = 2;
constexpr int kPadL1 = 0x400;
constexpr int kPadR1 = 0x800;
constexpr int kGuideEnter = 0;
constexpr int kGuideBack = 1;
constexpr int kGuideL1 = 4;
constexpr int kGuideR1 = 5;
constexpr const char *kHintName = "myfolders_hints";
constexpr const char *kHintRightName = "myfolders_hints_right";
constexpr float kHintLeft = 12.0f;
constexpr float kHintTop = 1038.0f;
constexpr float kHintWidth = 760.0f;
constexpr float kHintScale = 0.80f;
constexpr float kHintRightStart = 1500.0f;
constexpr float kHintLeadPad = 8.0f;
constexpr float kHintRightEdge = 1920.0f - kHintLeft - kHintLeadPad;
constexpr int kHintRightSettle = 120;

extern std::string open_page;
extern std::string pending_focus;
extern uint32_t refresh_manager;

XMLElement *add_row(XMLDocument &doc, XMLElement *list, const char *tag,
                    const std::string &id, const std::string &title,
                    const std::string &second_title, const char *icon);
void add_label(XMLDocument &doc, XMLElement *list, const char *id,
               const std::string &title, bool centered = false);
XMLElement *begin_settings_doc(XMLDocument &doc, const char *id,
                               const std::string &title);
std::string print_settings_doc(XMLDocument &doc);
std::string doubled_slashes(const std::string &path);
std::string folder_pick_xml();

bool our_page_open();
MonoClass *settings_class(const char *name);
MonoObject *current_setting_page();
void queue_page_refresh(MonoObject *element, const char *page);
void run_pending_page_refresh();
void run_page_buttons();

void align_right_hints();
void drop_hint_strip();
void spawn_hint_strip(MonoObject *page);
