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

// MyFolders loader. Follows the way nexHEN's daemon loads its home screen
// module, reduced to that one job.

#include "globals.h"
#include "log.h"
#include "process.h"
#include "sdk_defs.h"
#include "system.h"
#include "system_includes.h"
#include "version.h"

#include "elfldr.h"
#include "migrate.h"

#include "nineS.hpp"

#include <sys/proc.h>

extern "C" {
extern const uint8_t _binary_module_elf_start[], _binary_module_elf_end[];
extern const uint8_t _binary_icon_folder_png_start[],
    _binary_icon_folder_png_end[];
extern const uint8_t _binary_icon_folder_add_png_start[],
    _binary_icon_folder_add_png_end[];
}

static constexpr char kLoaderFile[] = SYS_TMP "loader.txt";
static constexpr char kWorkerFile[] = SYS_TMP "shellui_worker.txt";
static constexpr char kNexhenWorker[] = SYSTEM_TMP "nexHEN/shellui_worker.txt";
static constexpr char kNexhenFolders[] = DATA_DIR "nexHEN/folders.json";
static constexpr char kStarting[] = HEN_DIRECTORY "starting";
static constexpr int kSettleSeconds = 15;
static constexpr int kReadySeconds = 60;
static constexpr int kProvenSeconds = 90;
static constexpr int kAttempts = 3;

static process_info shell_process() {
  const pid_t pid = find_proc_by_name("SceShellUI");

  if (pid > 0)
    for (const auto &p : proc_list_light())
      if (p.process_id == pid)
        return p;

  return {};
}

static bool shell_settled(const process_info &p) {
  const uint64_t unsafe =
      P_PPWAIT | P_WEXIT | P_WKILLED | P_INEXEC | P_TRACED | P_STOPPED;

  return p.process_id > 0 && !(p.flags & unsafe) &&
         (p.state == SRUN || p.state == SSLEEP) &&
         process_age_ms(p) >= kSettleSeconds * 1000;
}

static bool resting() {
  const int state = sceSystemStateMgrGetCurrentState();

  return state == 300 || state == 500;
}

/* kstuff is active when memory may be both written and run. Without it the
 * home screen can't be hooked safely, so nothing is tried. */
static bool kernel_patched() {
  uint8_t probe[16]{};

  return sceKernelMprotect(probe, sizeof(probe), 0x7) >= 0;
}

static bool wait_for_kstuff() {
  for (int i = 0; i < 20; i++) {
    if (kernel_patched())
      return true;

    sleep(1);
  }

  return false;
}

/* Tells one build of the module from another. */
static uint64_t module_print() {
  uint64_t hash = 0xcbf29ce484222325ull;

  for (const uint8_t *p = _binary_module_elf_start; p < _binary_module_elf_end;
       p++)
    hash = (hash ^ *p) * 0x100000001b3ull;

  return hash;
}

/* A file that says which process something belongs to. */
static void note_process(const char *path, const process_info &p,
                         uint64_t print = 0) {
  if (FILE *file = fopen(path, "w")) {
    fprintf(file, "%lld %lld %llx\n", (long long)p.process_id,
            (long long)p.born_microseconds, (unsigned long long)print);
    fclose(file);
  }
}

static bool noted_process(const char *path, process_info &p,
                          uint64_t *print = nullptr) {
  FILE *file = fopen(path, "r");
  long long pid = 0, born = 0;
  unsigned long long build = 0;

  if (!file)
    return false;

  const bool read = fscanf(file, "%lld %lld %llx", &pid, &born, &build) >= 2;

  fclose(file);
  p.process_id = (pid_t)pid;
  p.born_microseconds = born;

  if (print)
    *print = build;

  return read;
}

static bool loader_running(process_info &old) {
  return noted_process(kLoaderFile, old) && old.process_id != getpid() &&
         same_instance(get_process(old.process_id), old);
}

/* Only one loader may look after the home screen: a new one ends the old. */
static void take_over() {
  process_info old;

  if (loader_running(old)) {
    hen_log(INFO, "[Loader] Ending the loader that was running (pid %d)",
            (int)old.process_id);
    kill(old.process_id, SIGKILL);
    wait_for(3000, 100, [&] {
      return !same_instance(get_process(old.process_id), old);
    });
  }

  note_process(kLoaderFile, get_process(getpid()));
}

/* The note survives a crash of the whole console, so a start that ends in one
 * is not repeated by itself at the next jailbreak. */
static void mark_starting() {
  const int fd = open(kStarting, O_WRONLY | O_CREAT | O_TRUNC, 0666);

  if (fd < 0)
    return;

  fsync(fd);
  close(fd);
  sync();
}

static void copy_if_missing(const char *from, const char *to) {
  if (path_exists(to))
    return;

  const std::string text = read_text_file(from);

  if (!text.empty() &&
      write_asset(to, (const uint8_t *)text.data(), text.size(), false))
    hen_log(INFO, "[Loader] Took over the folders made with nexHEN");
}

static void note_image(const ElfImage &image) {
  if (image.pid <= 0 || !image.base || !image.size)
    return;

  char path[96];

  snprintf(path, sizeof(path), SYS_TMP "shellui_image_%lx.txt",
           (unsigned long)image.base);

  if (FILE *file = fopen(path, "w")) {
    fprintf(file, "%d %lx %zx %lx %zx %lx %zx %lx %zx %lx\n", (int)image.pid,
            (unsigned long)image.base, image.size, (unsigned long)image.support,
            image.support_size, (unsigned long)image.stager, image.stager_size,
            (unsigned long)image.data, image.data_size,
            (unsigned long)image.stop);
    fclose(file);
  }
}

enum class Result { Ready, Failed, Unsupported, Silent, ShellGone };

static Result load_module(const process_info &shell) {
  const size_t size = _binary_module_elf_end - _binary_module_elf_start;
  ElfImage image;

  remove(SHELLUI_READY_MARKER);
  remove(SHELLUI_FAILED_MARKER);

  const bool injected = inject_elf(shell.process_id, _binary_module_elf_start,
                                   size, true, &image);

  hen_log(INFO, "[Loader] Module %s SceShellUI pid %d",
          injected ? "added to" : "could not be added to",
          (int)shell.process_id);

  if (injected)
    note_image(image);

  for (int i = 0; i < (injected ? kReadySeconds : 5); i++) {
    if (path_exists(SHELLUI_READY_MARKER)) {
      note_process(kWorkerFile, shell, module_print());
      return Result::Ready;
    }

    if (path_exists(SHELLUI_FAILED_MARKER))
      return Result::Unsupported;

    if (!same_instance(shell_process(), shell))
      return Result::ShellGone;

    sleep(1);
  }

  /* loaded but silent: a second copy on top could only make things worse */
  return injected ? Result::Silent : Result::Failed;
}

int main() {
  hen_tmp_prepare();
  mkdir(HEN_DIRECTORY, 0777);
  mkdir(ASSETS_DIR, 0777);
  mkdir(ICONS_DIR, 0777);
  mkdir(ASSETS_DIR "folders", 0777);
  sceKernelSetProcessName(NAME " Loader");
  set_logger([](const char *line) { hen_log(INFO, "%s", line); });
  hen_log(INFO, "[Loader] MyFolders %s starting", version_name);

  signal(SIGCHLD, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);
  elfldr_raise_privileges(getpid());

  process_info other;

  if (path_exists(kStarting) && loader_running(other)) {
    notify("MyFolders is already starting. Give it a minute.");
    return 0;
  }

  if (path_exists(kStarting)) {
    remove(kStarting);
    hen_log(WARN, "[Loader] The last start did not finish, not starting now");
    notify("MyFolders didn't start: the last start was cut short.\n"
           "Your games are fine. Start MyFolders again to retry.");
    return 0;
  }

  process_info nexhen;

  if (noted_process(kNexhenWorker, nexhen) &&
      same_instance(shell_process(), nexhen)) {
    hen_log(WARN, "[Loader] nexHEN is in the home screen, not starting");
    notify("nexHEN is running and has the same folders.\n"
           "Use nexHEN or MyFolders, not both.");
    return 0;
  }

  if (!wait_for_kstuff()) {
    hen_log(WARN, "[Loader] kstuff is not active, not starting");
    notify("MyFolders needs kstuff.\n"
           "Load kstuff-ng, wait 10 seconds, then start MyFolders again.");
    return 0;
  }

  take_over();

  const int moved = mf1_migrate("/data/myfolders", "/system_data/priv/mms/app.db",
                                "/user/app", HOME_FOLDERS_FILE);

  if (moved < 0)
    notify("MyFolders: some games hidden by version 1 may still be hidden.\n"
           "It will try again at the next start.");
  else if (moved > 0)
    hen_log(INFO, "[Loader] Moved %d folder(s) from version 1", moved);

  copy_if_missing(kNexhenFolders, HOME_FOLDERS_FILE);
  write_asset(ICONS_DIR "icon_folder.png", _binary_icon_folder_png_start,
              _binary_icon_folder_png_end - _binary_icon_folder_png_start,
              false);
  write_asset(ICONS_DIR "icon_folder_add.png",
              _binary_icon_folder_add_png_start,
              _binary_icon_folder_add_png_end -
                  _binary_icon_folder_add_png_start,
              false);

  user_service_param param{};

  param.priority = KERNEL_PRIO_FIFO_HIGHEST;
  sceUserServiceInitialize(&param);

  process_info loaded{}, already;
  uint64_t already_print = 0;
  int64_t loaded_at = 0;
  int failures = 0;
  bool greeted = false;

  /* the same copy of the module may still be there from the last loader */
  if (noted_process(kWorkerFile, already, &already_print) &&
      already_print == module_print() &&
      same_instance(shell_process(), already) &&
      path_exists(SHELLUI_READY_MARKER)) {
    hen_log(INFO, "[Loader] Folders are already in the home screen");
    notify("MyFolders is already running.");
    loaded = already;
    loaded_at = uptime_ms() - (kProvenSeconds + 1) * 1000;
    greeted = true;
  }

  for (;; sleep(1)) {
    const process_info shell = shell_process();
    const bool proven =
        loaded_at && uptime_ms() - loaded_at > kProvenSeconds * 1000;

    if (proven && path_exists(kStarting))
      remove(kStarting);

    if (shell.process_id <= 0 || same_instance(shell, loaded))
      continue;

    if (loaded.process_id > 0 && !proven) {
      hen_log(ERROR, "[Loader] The home screen restarted %lld s after folders "
                     "were added, leaving it alone",
              (long long)(uptime_ms() - loaded_at) / 1000);
      remove(kStarting);
      notify("MyFolders stopped: the home screen restarted.\n"
             "Your games are fine. Folders are off until you start it again.");
      return 0;
    }

    if (resting() || !shell_settled(shell))
      continue;

    if (!greeted)
      launch_by_uri("pshomeui:navigateToHome?bootCondition=psButton");

    mark_starting();

    const Result result = load_module(shell);

    if (result == Result::Failed && ++failures < kAttempts) {
      remove(kStarting);
      sleep(5);
      continue;
    }

    if (result != Result::Ready) {
      hen_log(ERROR, "[Loader] Giving up (%d)", (int)result);
      remove(kStarting);
      notify(result == Result::Unsupported
                 ? "MyFolders can't add folders on this firmware.\n"
                   "Nothing was changed."
                 : "MyFolders couldn't add folders to the home screen.\n"
                   "Restart the PS5 and try once more.");
      return 0;
    }

    loaded = shell;
    loaded_at = uptime_ms();
    failures = 0;

    if (!greeted)
      notify("MyFolders is ready.\n"
             "Press Options on a game, then Add to Folder.");

    greeted = true;
  }
}
