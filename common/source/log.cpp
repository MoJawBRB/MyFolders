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

#include "log.h"
#include "globals.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include <mutex>
#include <string>


static constexpr size_t LOG_LINE_MAX = 2048;

static void echo_to_klog(log_level level, const char *line, size_t prefix) {
  static const char *const level_colours[] = {
      "\033[90m", "\033[36m", "\033[32m",     "\033[33m",
      "\033[35m", "\033[31m", "\033[1;97;41m"};

  klog_printf("%s%.*s\033[0m%s", level_colours[level], (int)prefix, line,
              line + prefix);
}

static void store_line(log_level level, const char *line, size_t size);

void hen_log(log_level level, const char *format, ...) {
  int saved = errno;
  char line[LOG_LINE_MAX];
  size_t prefix = 0;
  va_list args;

  level = hen_log_clamp(level);

  va_start(args, format);

  const size_t size =
      hen_log_format(level, format, args, line, sizeof(line), &prefix);

  va_end(args);

  echo_to_klog(level, line, prefix);
  store_line(level, line, size);

  errno = saved;
}



static std::mutex log_lock;
static FILE *log_stream = nullptr;
static bool log_warned = false;

static std::string log_name;

static void store_line(log_level level, const char *line, size_t size) {
  std::lock_guard<std::mutex> guard(log_lock);

  if (!log_stream && log_name.empty()) {
    char buffer[64] = {};

    if (sceKernelGetProcessName(getpid(), buffer) != 0 || !buffer[0]) {
      log_name = NAME;
    } else if (strcmp(buffer, "payload.elf")) {
      for (const char *c = buffer; *c; ++c)
        if (*c != '/' && *c != '\\' && (unsigned char)*c >= 0x20)
          log_name += *c;

      if (log_name.empty())
        log_name = NAME;

      bool ours = log_name.rfind(NAME " ", 0) == 0;

      if (ours)
        log_name.erase(0, strlen(NAME " "));

      if (log_name == "SceShellUI") {
        log_name = "shellui";
        ours = true;
      }

      if (ours)
        log_name = lower_text(log_name);
    }
  }

  if (!log_stream && !log_name.empty()) {
    const std::string path =
        std::string(HEN_DIRECTORY "logs/") + log_name + ".txt";
    struct stat info = {};

    mkdir(HEN_DIRECTORY "logs", 0777);

    if (stat(path.c_str(), &info) == 0 && info.st_size > 4 * 1024 * 1024)
      truncate(path.c_str(), 0);

    log_stream = fopen(path.c_str(), "a");

    if (!log_stream && !log_warned) {
      log_warned = true;
      klog_printf("[Log] Could not open %s (errno %d)\n", path.c_str(), errno);
    }
  }

  if (!log_stream)
    return;

  fwrite(line, 1, size, log_stream);
  fflush(log_stream);

  if (level != INFO && level != PASS)
    fsync(fileno(log_stream));
}

void hen_log_hold(void) {}

void hen_log_release(void) {}

void clear_logs(void) {
  std::lock_guard<std::mutex> guard(log_lock);

  if (log_stream) {
    fclose(log_stream);
    log_stream = nullptr;
  }

  log_name.clear();
  log_warned = false;

  static bool kept = false;
  const std::string logs = HEN_DIRECTORY "logs/";
  const std::string previous = logs + "previous/";
  bool rotate = false;

  for (const char *name : {"daemon.txt", "shellui.txt"}) {
    struct stat info {};

    rotate |= !stat((logs + name).c_str(), &info) && info.st_size > 0;
  }

  rotate = rotate && !kept;

  mkdir(previous.c_str(), 0777);

  if (rotate)
    if (DIR *old = opendir(previous.c_str())) {
      while (dirent *entry = readdir(old))
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
          unlink((previous + entry->d_name).c_str());

      closedir(old);
    }

  DIR *dir = opendir(logs.c_str());

  if (!dir)
    return;

  while (dirent *entry = readdir(dir)) {
    std::string name = entry->d_name;

    if (name == "." || name == ".." || name == "previous")
      continue;

    if (name == "bootstrapper.txt") {
      if (!rotate || rename((logs + name).c_str(), (previous + name).c_str()))
        unlink((logs + name).c_str());

      continue;
    }

    if (rotate) {
      const int source = open((logs + name).c_str(), O_RDONLY);
      const int target = source < 0 ? -1
                                    : open((previous + name).c_str(),
                                           O_WRONLY | O_CREAT | O_TRUNC, 0644);
      char buffer[8192];
      ssize_t count;

      while (target >= 0 &&
             (count = read(source, buffer, sizeof(buffer))) != 0) {
        if (count < 0 && errno == EINTR)
          continue;

        if (count < 0 || write(target, buffer, count) != count)
          break;
      }

      if (source >= 0)
        close(source);

      if (target >= 0)
        close(target);

      truncate((logs + name).c_str(), 0);
    }
  }

  closedir(dir);
  kept = true;
}

