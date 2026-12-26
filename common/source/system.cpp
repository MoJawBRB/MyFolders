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
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"

#include <stdarg.h>
#include <time.h>

int64_t uptime_ms() {
  struct timespec now {};

  clock_gettime(CLOCK_MONOTONIC, &now);

  return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

bool write_asset(const char *path, const uint8_t *data, size_t size,
                 bool durable) {
  std::string temporary = std::string(path) + ".tmp";
  int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);

  if (fd < 0) {
    hen_log(ERROR, "[File] Cannot create %s: errno=%d (%s)", temporary.c_str(),
            errno, strerror(errno));
    return false;
  }

  bool ok = write_all(fd, data, size) && (!durable || fsync(fd) == 0);

  if (close(fd))
    ok = false;

  if (ok && !rename(temporary.c_str(), path))
    return true;

  hen_log(ERROR, "[File] Cannot %s %s (%zu bytes): errno=%d",
          ok ? "rename the temporary file to" : "write", path, size, errno);
  unlink(temporary.c_str());

  return false;
}

std::string read_text_file(const std::string &path) {
  std::string text;
  FILE *file = fopen(path.c_str(), "rb");

  if (!file)
    return text;

  char buffer[4096];
  size_t count;

  while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
    text.append(buffer, count);

  fclose(file);

  return text;
}

std::string sfo_text(const std::string &sfo, const char *wanted) {
  uint32_t header[5];

  if (sfo.size() < sizeof(header) || memcmp(sfo.data(), "\0PSF", 4) != 0)
    return "";

  memcpy(header, sfo.data(), sizeof(header));

  size_t keys = header[2];
  size_t values = header[3];

  for (size_t i = 0; i < header[4]; ++i) {
    uint16_t key = 0;
    uint32_t length = 0, offset = 0;
    size_t entry = sizeof(header) + i * 16;

    if (entry + 16 > sfo.size())
      break;

    memcpy(&key, sfo.data() + entry, sizeof(key));
    memcpy(&length, sfo.data() + entry + 4, sizeof(length));
    memcpy(&offset, sfo.data() + entry + 12, sizeof(offset));

    if (keys + key >= sfo.size() || values + offset + length > sfo.size())
      continue;

    if (strncmp(sfo.data() + keys + key, wanted, sfo.size() - keys - key) != 0)
      continue;

    const char *text = sfo.data() + values + offset;

    return std::string(text, strnlen(text, length));
  }

  return "";
}

bool path_exists(const char *path) {
  struct stat st;

  return path && !stat(path, &st);
}

bool touch_file(const char *path) {
  int fd = path ? open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666) : -1;

  if (fd < 0)
    return false;

  close(fd);

  return true;
}

size_t fsize(const char *path) {
  struct stat st;

  return path && !stat(path, &st) && st.st_size >= 0 ? st.st_size : 0;
}

size_t read_all(int fd, void *buffer, size_t size) {
  uint8_t *bytes = static_cast<uint8_t *>(buffer);
  size_t used = 0;

  while (used < size) {
    ssize_t count = read(fd, bytes + used, size - used);

    if (count < 0 && errno == EINTR)
      continue;

    if (count <= 0)
      break;

    used += count;
  }

  return used;
}

bool write_all(int fd, const void *buffer, size_t size) {
  const uint8_t *bytes = static_cast<const uint8_t *>(buffer);
  size_t used = 0;

  while (used < size) {
    ssize_t count = write(fd, bytes + used, size - used);

    if (count < 0 && errno == EINTR)
      continue;

    if (count <= 0)
      return false;

    used += count;
  }

  return true;
}

uint64_t fnv_hash(const void *data, size_t size) {
  const uint8_t *bytes = static_cast<const uint8_t *>(data);
  uint64_t hash = 14695981039346656037ULL;

  for (size_t i = 0; i < size; i++) {
    hash ^= bytes[i];
    hash *= 1099511628211ULL;
  }

  return hash;
}

bool list_dir(const std::string &path, std::vector<std::string> &names) {
  DIR *dir = opendir(path.c_str());

  if (!dir)
    return false;

  while (dirent *entry = readdir(dir))
    if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
      names.push_back(entry->d_name);

  closedir(dir);

  return true;
}

intptr_t find_symbol(pid_t pid, std::initializer_list<const char *> libraries,
                     const char *symbol) {
  for (const char *library : libraries) {
    uint32_t handle = 0;

    if (kernel_dynlib_handle(pid, library, &handle) || !handle)
      continue;

    if (intptr_t address = kernel_dynlib_dlsym(pid, handle, symbol))
      return address;
  }

  return 0;
}

intptr_t find_symbol(std::initializer_list<const char *> libraries,
                     const char *symbol) {
  return find_symbol(getpid(), libraries, symbol);
}

std::string clean_utf8(const std::string &text, size_t limit) {
  std::string cleaned;

  cleaned.reserve(text.size());

  for (size_t at = 0; at < text.size();) {
    const unsigned char lead = text[at];
    size_t length = 0;

    if (lead < 0x80)
      length = 1;
    else if (lead >= 0xc2 && lead <= 0xdf)
      length = 2;
    else if (lead >= 0xe0 && lead <= 0xef)
      length = 3;
    else if (lead >= 0xf0 && lead <= 0xf4)
      length = 4;

    bool valid = length && at + length <= text.size();

    for (size_t i = 1; valid && i < length; i++)
      valid = (static_cast<unsigned char>(text[at + i]) & 0xc0) == 0x80;

    if (valid && length > 2) {
      const unsigned char second = text[at + 1];

      valid = !(lead == 0xe0 && second < 0xa0) &&
              !(lead == 0xed && second > 0x9f) &&
              !(lead == 0xf0 && second < 0x90) &&
              !(lead == 0xf4 && second > 0x8f);

      if (valid && lead == 0xef && second == 0xbf)
        valid = static_cast<unsigned char>(text[at + 2]) < 0xbe;
    }

    if (valid && length == 1 && lead < 0x20 && lead != '\t' && lead != '\n' &&
        lead != '\r')
      valid = false;

    const std::string piece = valid ? text.substr(at, length) : "?";

    if (cleaned.size() + piece.size() > limit)
      break;

    cleaned += piece;
    at += valid ? length : 1;
  }

  return cleaned;
}

std::string trim_text(const std::string &text) {
  const size_t first = text.find_first_not_of(" \t\r\n");

  if (first == std::string::npos)
    return {};

  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string base_name(const std::string &full_path) {
  const size_t last_slash = full_path.find_last_of("/\\");

  return last_slash == std::string::npos ? full_path
                                         : full_path.substr(last_slash + 1);
}

std::string ini_line(const std::string &line) {
  const size_t cut = line.find_first_of(";#");

  return trim_text(cut == std::string::npos ? line : line.substr(0, cut));
}

std::string upper_text(std::string text) {
  for (char &c : text)
    c = toupper((unsigned char)c);

  return text;
}

std::string lower_text(std::string text) {
  for (char &c : text)
    c = tolower((unsigned char)c);

  return text;
}

int notify(const char *format, ...) {
  notify_request request{};
  va_list args;

  va_start(args, format);
  vsnprintf(request.message, sizeof(request.message) - 2, format, args);
  va_end(args);

  return sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

static void *sce_dlsym(int handle, const char *symbol, bool warn = true) {
  void *found = nullptr;
  int result = sceKernelDlsym(handle, symbol, &found);

  if (found)
    return found;

  char nid[12] = {};

  nid_encode(symbol, nid);

  found = (void *)kernel_dynlib_resolve(getpid(), (uint32_t)handle, nid);

  if (!found && warn)
    hen_log(WARN, "[LaunchUri] %s did not resolve (dlsym %#x, NID %s)", symbol,
            result, nid);

  return found;
}

void *resolve_sdk_export(int handle, const char *name,
                         const char *required_by) {
  void *address = handle >= 0 ? sce_dlsym(handle, name, false) : nullptr;
  for (int other = 1; !address && other < 200; ++other)
    sceKernelDlsym(other, name, &address);

  if (!address && required_by)
    hen_log(FAIL, "[%s] %s is missing", required_by, name);
  return address;
}

int launch_by_uri(const char *uri) {
  static int (*launch)(const char *, launch_uri_params *) = nullptr;
  static int state = -1;

  if (state < 0) {
    state = 0;

    static const char *const paths[] = {
        "/system_ex/common_ex/lib/libSceShellUIUtil.sprx", nullptr};

    int handle = -1;

    for (const char *const *path = paths; *path && handle < 0; ++path) {
      handle = sceKernelLoadStartModule(*path, 0, 0, 0, 0, 0);

      if (handle < 0)
        hen_log(ERROR, "[LaunchUri] Load %s -> %#x (file %s)", *path, handle,
                path_exists(*path) ? "exists" : "missing");
    }

    if (handle >= 0) {
      auto initialize =
          (int (*)())sce_dlsym(handle, "sceShellUIUtilInitialize");

      launch = (decltype(launch))sce_dlsym(handle, "sceShellUIUtilLaunchByUri");

      if (initialize && launch) {
        initialize();
        state = 1;
      } else {
        hen_log(FAIL, "[LaunchUri] libSceShellUIUtil is missing %s",
                !initialize ? "sceShellUIUtilInitialize"
                            : "sceShellUIUtilLaunchByUri");
      }
    }
  }

  if (!uri || state != 1) {
    hen_log(FAIL, "[LaunchUri] Not launching: %s",
            !uri ? "no URI" : "the module is unavailable");

    return 1;
  }

  launch_uri_params params{};

  params.size = sizeof(launch_uri_params);

  int user_result = sceUserServiceGetForegroundUser(&params.user_id);

  if (user_result) {
    params.user_id = -1;
    hen_log(WARN,
            "[LaunchUri] No foreground user (result %#x); launching with user "
            "-1",
            user_result);
  }

  int result = launch(uri, &params);

  hen_log(result ? FAIL : PASS, "[LaunchUri] %s -> %#x", uri, result);

  return result;
}
