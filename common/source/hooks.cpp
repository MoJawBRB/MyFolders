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

#include "hooks.h"
#include "globals.h"
#include "log.h"
#include "process.h"
#include "system.h"
#include "system_includes.h"

#include "hde64.h"

#include <sys/param.h>



bool has_hv_bypass = false;

static bool make_rwx(uint64_t addr, size_t length) {
  uint64_t page = addr & ~(PAGE_SIZE - 1);
  size_t size = ((addr + length - page + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1));

  if (has_hv_bypass && sceKernelMprotect((void *)page, size, PROT_RWX) == 0)
    return true;

  if (kernel_mprotect(getpid(), page, size, PROT_RWX) == 0)
    return true;

  return !has_hv_bypass && sceKernelMprotect((void *)page, size, PROT_RWX) == 0;
}

static std::vector<persistent_hook_t> g_hook_registry;
static bool g_registry_loaded = false;

static std::string get_registry_path() {
  std::string tid = proc_tid(getpid());

  return SYS_TMP "hooks_" + tid + ".bin";
}

static_assert(MIN_HOOK_LENGTH == 14, "jump encodings assume 14 bytes");

static size_t emit_jump(uint8_t *out, uint64_t destination) {
  const uint8_t op[] = {0xff, 0x25, 0, 0, 0, 0};

  memcpy(out, op, sizeof(op));
  memcpy(out + 6, &destination, sizeof(destination));

  return MIN_HOOK_LENGTH;
}

static void write_jump(uint64_t address, uint64_t destination) {
  make_rwx(address, MIN_HOOK_LENGTH);
  emit_jump((uint8_t *)address, destination);
}

static inline size_t calc_hook_length(uint64_t address) {
  size_t size = 0;

  while (size < MIN_HOOK_LENGTH) {
    make_rwx(address + size, 16);

    hde64s hs;
    uint32_t len = hde64_disasm((void *)(address + size), &hs);

    if (hs.flags & F_ERROR || len == 0)
      return 0;

    size += len;
  }

  return size;
}

static bool near(uint64_t from, uint64_t to, int64_t range = INT32_MAX) {
  int64_t distance = (int64_t)to - (int64_t)from;

  return distance >= -range && distance <= range;
}

static size_t relocate_code(uint8_t *out, const uint8_t *code, size_t length,
                            uint64_t address) {
  size_t written = 0;

  for (size_t off = 0; off < length;) {
    hde64s hs;
    uint32_t len = hde64_disasm(code + off, &hs);

    if ((hs.flags & F_ERROR) || !len || off + len > length)
      return 0;

    const uint8_t *insn = code + off;
    const uint64_t next = address + off + len;
    uint8_t *dst = out + written;
    bool rip_relative =
        (hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5;

    if (hs.flags & F_RELATIVE) {
      int64_t displacement =
          (hs.flags & F_IMM8) ? (int8_t)hs.imm.imm8 : (int32_t)hs.imm.imm32;
      uint64_t target = next + displacement;

      if (target >= address && target < address + length)
        return 0;

      if (hs.opcode == 0xe8) {
        const uint8_t op[] = {0xff, 0x15, 0x02, 0, 0, 0, 0xeb, 0x08};

        memcpy(dst, op, sizeof(op));
        memcpy(dst + sizeof(op), &target, sizeof(target));
        written += sizeof(op) + sizeof(target);
      } else if (hs.opcode == 0xe9 || hs.opcode == 0xeb) {
        written += emit_jump(dst, target);
      } else if (hs.opcode >= 0x70 && hs.opcode <= 0x7f) {
        dst[0] = hs.opcode ^ 1;
        dst[1] = MIN_HOOK_LENGTH;
        written += 2 + emit_jump(dst + 2, target);
      } else if (hs.opcode == 0x0f && hs.opcode2 >= 0x80 &&
                 hs.opcode2 <= 0x8f) {
        dst[0] = (uint8_t)(0x70 | (hs.opcode2 & 0x0f)) ^ 1;
        dst[1] = MIN_HOOK_LENGTH;
        written += 2 + emit_jump(dst + 2, target);
      } else {
        return 0;
      }
    } else if (rip_relative) {
      const size_t immediate = (hs.flags & F_IMM64)   ? 8
                               : (hs.flags & F_IMM32) ? 4
                               : (hs.flags & F_IMM16) ? 2
                               : (hs.flags & F_IMM8)  ? 1
                                                      : 0;
      const size_t disp_at = len - immediate - 4;
      int32_t disp;

      memcpy(&disp, insn + disp_at, sizeof(disp));

      const uint64_t target = next + (int64_t)disp;
      const uint64_t moved = (uint64_t)dst + len;

      if (!near(moved, target))
        return 0;

      memcpy(dst, insn, len);

      const int32_t fixed = (int32_t)((int64_t)target - (int64_t)moved);

      memcpy(dst + disp_at, &fixed, sizeof(fixed));
      written += len;
    } else {
      memcpy(dst, insn, len);
      written += len;
    }

    off += len;
  }

  return written + emit_jump(out + written, address + length);
}

static void load_registry() {
  std::string path = get_registry_path();
  FILE *f = fopen(path.c_str(), "rb");

  if (!f) {
    g_registry_loaded = true;
    return;
  }

  registry_header_t header;

  if (fread(&header, sizeof(registry_header_t), 1, f) != 1) {
    fclose(f);
    g_registry_loaded = true;
    return;
  }

  if (header.session_pid != getpid()) {
    hen_log(INFO, "[HOOK] Discarding %s: it belongs to pid %d, this is pid %d",
            path.c_str(), (int)header.session_pid, (int)getpid());
    fclose(f);
    remove(path.c_str());
    g_registry_loaded = true;

    return;
  }

  if (header.hook_count > 0 && header.hook_count <= 256) {
    g_hook_registry.resize(header.hook_count);

    if (fread(g_hook_registry.data(), sizeof(persistent_hook_t),
              header.hook_count, f) != header.hook_count)
      g_hook_registry.clear();
  }

  fclose(f);

  std::erase_if(g_hook_registry, [](const persistent_hook_t &hook) {
    return !hook.address || !hook.hook_len || hook.hook_len > 32;
  });

  g_registry_loaded = true;
}

void restore_hooks() {
  if (!g_registry_loaded)
    load_registry();

  for (const persistent_hook_t &hook : g_hook_registry) {
    if (!hook.address || !hook.hook_len || hook.hook_len > 32 ||
        !make_rwx(hook.address, hook.hook_len))
      continue;

    memcpy((void *)hook.address, hook.original_bytes, hook.hook_len);
  }

  hen_log(INFO, "[HOOK] Restore pass done over %zu hook(s) recorded by pid %d",
          g_hook_registry.size(), (int)getpid());
}

void *detour_function(uint64_t address, void *destination) {
  if (!address || !destination)
    return NULL;

  if (!g_registry_loaded) {
    load_registry();
  }

  persistent_hook_t *entry = nullptr;

  for (auto &h : g_hook_registry) {
    if (h.address == address) {
      entry = &h;
      break;
    }
  }

  size_t hook_len;
  uint8_t clean_bytes[32];

  if (entry) {
    hook_len = entry->hook_len;
    memcpy(clean_bytes, entry->original_bytes, hook_len);
  } else {
    hook_len = calc_hook_length(address);

    if (!hook_len || hook_len > 32) {
      hen_log(WARN,
              "[HOOK] 0x%lX has a prologue that cannot be decoded (length "
              "%zu), leaving it unhooked",
              (unsigned long)address, hook_len);
      return NULL;
    }

    memcpy(clean_bytes, (void *)address, hook_len);
  }

  size_t insn_len = 0;
  size_t insn_off = hook_len;
  uint8_t *trampoline = nullptr;

  for (size_t off = 0; off < hook_len;) {
    hde64s hs;
    uint32_t len = hde64_disasm(clean_bytes + off, &hs);

    if (hs.flags & F_ERROR || len == 0)
      break;

    if (((hs.flags & F_MODRM) && hs.modrm_mod == 0 && hs.modrm_rm == 5) ||
        (hs.flags & F_RELATIVE)) {
      insn_len = len;
      insn_off = off;
      break;
    }

    off += len;
  }

  if (insn_off < hook_len) {
    char insn[3 * 15 + 1] = {};

    for (size_t i = 0; i < insn_len && i < 15; ++i)
      snprintf(insn + i * 3, 4, " %02x", clean_bytes[insn_off + i]);

    const uint64_t base = address & ~(uint64_t)(PAGE_SIZE - 1);

    for (uint64_t step = 1; step <= 512 && !trampoline; step++)
      for (int side = 0; side < 2 && !trampoline; side++) {
        uint64_t hint = side ? base + step * 0x100000 : base - step * 0x100000;
        void *page = mmap((void *)hint, PAGE_SIZE, PROT_READ | PROT_WRITE,
                          MAP_ANON | MAP_PRIVATE, -1, 0);

        if (page == MAP_FAILED)
          continue;

        if (near(address, (uint64_t)page, 0x20000000) &&
            make_rwx((uint64_t)page, PAGE_SIZE))
          trampoline = (uint8_t *)page;
        else
          munmap(page, PAGE_SIZE);
      }

    if (!trampoline ||
        !relocate_code(trampoline, clean_bytes, hook_len, address)) {
      hen_log(WARN,
              "[HOOK] 0x%lX has position-dependent code at +%lu (%s ) that "
              "cannot be relocated, leaving it unhooked",
              (unsigned long)address, (unsigned long)insn_off, insn);

      if (trampoline)
        munmap(trampoline, PAGE_SIZE);

      return NULL;
    }
  }

  if (!entry) {
    persistent_hook_t new_entry{};

    new_entry.address = address;
    new_entry.hook_len = hook_len;
    memcpy(new_entry.original_bytes, clean_bytes, hook_len);

    g_hook_registry.push_back(new_entry);

    if (FILE *registry = fopen(get_registry_path().c_str(), "wb")) {
      registry_header_t header;

      header.session_pid = getpid();
      header.hook_count = g_hook_registry.size();

      fwrite(&header, sizeof(registry_header_t), 1, registry);

      if (header.hook_count > 0)
        fwrite(g_hook_registry.data(), sizeof(persistent_hook_t),
               header.hook_count, registry);

      fclose(registry);
    }
  }

  if (!trampoline) {
    trampoline = (uint8_t *)malloc(hook_len + MIN_HOOK_LENGTH);

    if (!trampoline)
      return NULL;

    make_rwx((uint64_t)trampoline, hook_len + MIN_HOOK_LENGTH);
    memcpy(trampoline, clean_bytes, hook_len);
    write_jump((uint64_t)(trampoline + hook_len), address + hook_len);
  }

  if (!make_rwx(address, hook_len))
    hen_log(WARN,
            "[HOOK] mprotect failed at 0x%lX (hv_bypass=%d) - writing "
            "anyway, the page is usually already writable",
            (unsigned long)address, has_hv_bypass);

  uint8_t xo_jump[MIN_HOOK_LENGTH] = {0x49, 0xBB};
  const uint8_t xo_tail[] = {0x41, 0xFF, 0xE3, 0x90};
  const uint64_t xo_target = (uint64_t)destination;

  memcpy(xo_jump + 2, &xo_target, sizeof(xo_target));
  memcpy(xo_jump + 10, xo_tail, sizeof(xo_tail));
  memcpy((void *)address, xo_jump, sizeof(xo_jump));

  return (void *)trampoline;
}

