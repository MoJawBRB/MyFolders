# MyFolders 2 - folders inside the PS5 home screen
#   make        build MyFolders.elf
#   make test   desktop tests, no PS5 needed
#   make send PS5_HOST=192.168.1.50   send to the ELF loader (port 9021)
#
# Needs the ps-payload-dev SDK, see README.md.

PS5_PAYLOAD_SDK ?= /opt/ps-payload-sdk/ps5
PS5_PORT ?= 9021
PLATFORM := PS5
DEPS_DIR ?= $(abspath deps)
B := build

ifeq ($(filter clean test,$(MAKECMDGOALS)),)
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
include deps.mk
endif

INC   := -Icommon/headers -Imodule/headers -Ilegacy -I$(B) -I. $(addprefix -I,$(DEPS_INC))
WARN  := -Wall -Werror
BASE  := -Oz $(WARN) -ffunction-sections -fdata-sections $(INC) -MMD -MP
CXXF  := $(BASE) -std=c++2b
SQL   := -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_TEMP_STORE=3 \
         -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED

COMMON := $(patsubst %,$(B)/%.o,$(wildcard common/source/*.cpp common/source/*.c))
NINES  := $(patsubst $(NINES_DIR)/source/%.cpp,$(B)/nines/%.o,$(wildcard $(NINES_DIR)/source/*.cpp))
ELFLDR := $(B)/elfldr/ps5.o $(B)/elfldr/shared.o $(B)/elfldr/mem.o
HDE    := $(B)/hde64.o
PTRACE := $(B)/ptrace/libptrace.a
SCRIPTS := $(patsubst module/scripts/%.js,$(B)/js/%.o,$(wildcard module/scripts/*.js))
MODULE := $(patsubst %,$(B)/%.o,$(wildcard module/source/*.cpp)) $(B)/tinyxml2.o $(SCRIPTS)
LEGACY := $(patsubst %,$(B)/%.o,$(filter-out legacy/platform_host.c,$(wildcard legacy/*.c))) $(B)/sqlite3.o
ICONS  := $(B)/icon_folder.o $(B)/icon_folder_add.o

all: MyFolders.elf

# the module gets its own flags: no exceptions, as in nexHEN
$(B)/module/%.o: CXXF += -fno-exceptions -fno-rtti
$(B)/loader/%.o: CXXF += -fno-exceptions -fno-rtti

$(B)/patch_rev.h: $(wildcard module/source/*.cpp module/headers/*.h module/scripts/*.js)
	@mkdir -p $(dir $@)
	@echo '#define NEXHEN_PATCH_REV "'`cat $^ | sha256sum | cut -c1-16`'"' > $@

$(B)/module/source/%.cpp.o: module/source/%.cpp $(B)/patch_rev.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXF) -c $< -o $@
$(B)/common/source/%.cpp.o: common/source/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXF) -c $< -o $@
$(B)/loader/%.cpp.o: loader/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXF) -c $< -o $@
$(B)/common/source/%.c.o: common/source/%.c
	@mkdir -p $(dir $@)
	$(CC) $(BASE) -std=c11 -c $< -o $@
$(B)/legacy/%.c.o: legacy/%.c
	@mkdir -p $(dir $@)
	$(CC) -Os $(WARN) -ffunction-sections -fdata-sections -I. -Ilegacy -c $< -o $@
$(B)/sqlite3.o: third_party/sqlite/sqlite3.c
	@mkdir -p $(dir $@)
	$(CC) -Os $(SQL) -c $< -o $@
$(B)/nines/%.o: $(NINES_DIR)/source/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXF) -I$(NINES_DIR)/source -c $< -o $@
$(B)/elfldr/ps5.o: $(ELFLDR_DIR)/source/ps5/elfldr.c
	@mkdir -p $(dir $@)
	$(CC) $(BASE) -std=c11 -c $< -o $@
$(B)/elfldr/shared.o: $(ELFLDR_DIR)/source/shared/elfldr.c
	@mkdir -p $(dir $@)
	$(CC) $(BASE) -std=c11 -c $< -o $@
$(B)/elfldr/mem.o: $(ELFLDR_DIR)/source/shared/mem.c
	@mkdir -p $(dir $@)
	$(CC) $(BASE) -std=c11 -c $< -o $@
$(HDE): $(HDE_DIR)/hde64.c
	@mkdir -p $(dir $@)
	$(CC) $(BASE) -std=c11 -c $< -o $@
$(B)/tinyxml2.o: $(TINYXML2_DIR)/tinyxml2.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXF) -c $< -o $@
$(PTRACE):
	PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK) 	$(MAKE) --no-print-directory -C $(PTRACE_DIR) PLATFORM=ps5 OPT=-Oz BUILD_DIR=$(abspath $(B))/ptrace

# files built into the programs
$(B)/js/%.o: module/scripts/%.js
	@mkdir -p $(dir $@)
	cd module/scripts && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $(notdir $<) $(abspath $@)
$(B)/icon_%.o: assets/icon_%.png
	@mkdir -p $(dir $@)
	cd assets && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $(notdir $<) $(abspath $@)
$(B)/module_elf.o: $(B)/module.elf
	cd $(B) && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 module.elf module_elf.o

$(B)/module.elf: $(MODULE) $(COMMON) $(NINES) $(ELFLDR) $(HDE) $(PTRACE)
	$(CXX) $^ -o $@ -Wl,--gc-sections $(PTRACE) -lkernel_sys -lSceNotification -lSceSystemService -lSceSysCore -lSceUserService -lmonosgen-2.0 $(KERNEL_RW_WRAP)
	$(STRIP) --strip-unneeded --strip-debug $@

MyFolders.elf: $(B)/loader/main.cpp.o $(B)/module_elf.o $(ICONS) $(LEGACY) $(COMMON) $(NINES) $(ELFLDR) $(HDE) $(PTRACE)
	$(CXX) $^ -o $@ -Wl,--gc-sections $(PTRACE) -lkernel_sys -lSceNotification -lSceSystemService -lSceSysCore -lSceUserService -lSceAppInstUtil -lpthread $(KERNEL_RW_WRAP)
	$(STRIP) --strip-unneeded --strip-debug $@

send: MyFolders.elf
	$(PS5_PAYLOAD_SDK)/bin/prospero-deploy -h $(PS5_HOST) -p $(PS5_PORT) MyFolders.elf

test:
	node tests/scripts.test.js
clean:
	rm -rf $(B) MyFolders.elf

.PHONY: all send test clean
-include $(shell find $(B) -name '*.d' 2>/dev/null)
