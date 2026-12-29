APP_NAME    := LunaPulse
TITLE       := LunaPulse
TITLE_ID    := LUNA00001
VERSION     := 1.01
BUILD_SHA   ?= unknown
CONTENT_ID  := IV0000-LUNA00001_00-LUNAPULSE0000000

TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
BIN_DIR     := $(TOOLCHAIN)/bin/linux
CC          := $(BIN_DIR)/clang
LD          := $(BIN_DIR)/ld.lld
CREATE_FSELF:= $(BIN_DIR)/create-fself
CREATE_GP4  := $(BIN_DIR)/create-gp4
PKG_TOOL    := $(BIN_DIR)/PkgTool.Core

BUILD_DIR   := $(CURDIR)/build
OBJ_DIR     := $(BUILD_DIR)/obj
STAGE_DIR   := $(BUILD_DIR)/stage
SYS_DIR     := $(STAGE_DIR)/sce_sys
MAIN_SOURCE := src/main.c
API_SOURCE  := src/anilist.c src/anilist_json.c src/image_cache.c src/font_renderer.c src/updater.c
MAIN_OBJECT := $(OBJ_DIR)/main.o
API_OBJECTS := $(OBJ_DIR)/anilist.o $(OBJ_DIR)/anilist_json.o $(OBJ_DIR)/image_cache.o $(OBJ_DIR)/font_renderer.o $(OBJ_DIR)/updater.o
ELF         := $(BUILD_DIR)/$(APP_NAME).elf
OELF        := $(BUILD_DIR)/$(APP_NAME).oelf
EBOOT       := $(STAGE_DIR)/eboot.bin
PARAM_SFO   := $(SYS_DIR)/param.sfo
GP4         := $(STAGE_DIR)/$(APP_NAME).gp4
PKG         := $(BUILD_DIR)/$(APP_NAME).pkg

# Network is implemented with OpenOrbis SceNet/SceSsl/SceHttp (not libcurl).
# Typography uses the bundled stb_truetype renderer; SDL2_ttf is not in this SDK build.
LIBS        := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lScePad -lSceSysmodule -lSceAudioOut -lSceNet -lSceSsl -lSceHttp -lSceBgft -lSceAppInstUtil -lSDL2 -lSDL2_image -lm
CFLAGS      := -DLP_BUILD_VERSION=\"$(VERSION)\" -DLP_BUILD_SHA=\"$(BUILD_SHA)\" --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -Wall -Wextra -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include -isystem $(TOOLCHAIN)/include/SDL2
LDFLAGS     := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

.PHONY: all pkg clean check-tools stage-assets

all: pkg

check-tools:
	@test -n "$(TOOLCHAIN)" || { echo "OO_PS4_TOOLCHAIN is not set"; exit 1; }
	@test -x "$(CC)" || { echo "OpenOrbis clang not found: $(CC)"; exit 1; }
	@test -x "$(LD)" || { echo "OpenOrbis ld.lld not found: $(LD)"; exit 1; }
	@test -x "$(CREATE_FSELF)" || { echo "create-fself not found"; exit 1; }
	@test -x "$(CREATE_GP4)" || { echo "create-gp4 not found"; exit 1; }
	@test -x "$(PKG_TOOL)" || { echo "PkgTool.Core not found"; exit 1; }
	@test -f "$(TOOLCHAIN)/lib/libSDL2.a" -o -f "$(TOOLCHAIN)/lib/libSDL2.so" || { echo "OpenOrbis SDL2 library missing"; exit 1; }
	@test -f "$(TOOLCHAIN)/lib/libSDL2_image.a" -o -f "$(TOOLCHAIN)/lib/libSDL2_image.so" || { echo "OpenOrbis SDL2_image library missing"; exit 1; }
	@test -f assets/fonts/InterVariable.ttf || { echo "Bundled Inter font missing"; exit 1; }
	@test -f assets/fonts/OFL.txt || { echo "Inter font license missing"; exit 1; }

$(OBJ_DIR):
	@mkdir -p "$@"

$(BUILD_DIR):
	@mkdir -p "$@"

$(MAIN_OBJECT): $(MAIN_SOURCE) src/anilist.h src/anilist_json.h src/image_cache.h src/font_renderer.h src/updater.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$(MAIN_SOURCE)" -o "$@"

$(OBJ_DIR)/anilist.o: src/anilist.c src/anilist.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(OBJ_DIR)/anilist_json.o: src/anilist_json.c src/anilist_json.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(OBJ_DIR)/image_cache.o: src/image_cache.c src/image_cache.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(OBJ_DIR)/font_renderer.o: src/font_renderer.c src/font_renderer.h src/third_party/stb_truetype.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(OBJ_DIR)/updater.o: src/updater.c src/updater.h src/anilist.h | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(ELF): $(MAIN_OBJECT) $(API_OBJECTS) | $(BUILD_DIR)
	$(LD) $(MAIN_OBJECT) $(API_OBJECTS) -o "$@" $(LDFLAGS)

$(EBOOT): $(ELF) | check-tools
	@mkdir -p "$(STAGE_DIR)"
	$(CREATE_FSELF) -in="$(ELF)" -out="$(OELF)" --eboot "$(EBOOT)" --paid 0x3800000000000011

$(PARAM_SFO): | check-tools
	@mkdir -p "$(SYS_DIR)"
	$(PKG_TOOL) sfo_new "$@"
	$(PKG_TOOL) sfo_setentry "$@" APP_TYPE --type Integer --maxsize 4 --value 1
	$(PKG_TOOL) sfo_setentry "$@" APP_VER --type Utf8 --maxsize 8 --value "$(VERSION)"
	$(PKG_TOOL) sfo_setentry "$@" ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" CATEGORY --type Utf8 --maxsize 4 --value "gd"
	$(PKG_TOOL) sfo_setentry "$@" CONTENT_ID --type Utf8 --maxsize 48 --value "$(CONTENT_ID)"
	$(PKG_TOOL) sfo_setentry "$@" DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" TITLE --type Utf8 --maxsize 128 --value "$(TITLE)"
	$(PKG_TOOL) sfo_setentry "$@" TITLE_ID --type Utf8 --maxsize 12 --value "$(TITLE_ID)"
	$(PKG_TOOL) sfo_setentry "$@" VERSION --type Utf8 --maxsize 8 --value "$(VERSION)"

stage-assets: $(EBOOT) $(PARAM_SFO)
	@test -f sce_sys/icon0.png || { echo "Missing sce_sys/icon0.png"; exit 1; }
	@test -f sce_sys/pic0.png || { echo "Missing sce_sys/pic0.png"; exit 1; }
	@mkdir -p "$(STAGE_DIR)/sce_module" "$(STAGE_DIR)/assets/fonts"
	@cp assets/fonts/InterVariable.ttf assets/fonts/OFL.txt "$(STAGE_DIR)/assets/fonts/"
	@cp sce_sys/icon0.png sce_sys/pic0.png "$(SYS_DIR)/"
	@python3 scripts/prepare_assets.py "$(STAGE_DIR)"
	@for module in libc.prx libSceFios2.prx; do \
		if [ ! -s "$(TOOLCHAIN)/samples/SDL2/sce_module/$$module" ]; then echo "Required OpenOrbis runtime module missing: $$module"; exit 1; fi; \
		cp "$(TOOLCHAIN)/samples/SDL2/sce_module/$$module" "$(STAGE_DIR)/sce_module/$$module"; \
	done

$(GP4): stage-assets
	@cd "$(STAGE_DIR)" && "$(CREATE_GP4)" -out="$(GP4)" --content-id="$(CONTENT_ID)" --files "$$(find . -type f -printf '%P ')"
	@test -s "$@"

$(PKG): $(GP4) | check-tools
	@cd "$(STAGE_DIR)" && "$(PKG_TOOL)" pkg_build "$(GP4)" "$(BUILD_DIR)"
	@if [ ! -s "$(PKG)" ]; then \
		pkg_file="$$(find "$(BUILD_DIR)" -maxdepth 4 -type f -name '*.pkg' -print -quit)"; \
		if [ -z "$$pkg_file" ] || [ ! -s "$$pkg_file" ]; then echo "LibOrbisPkg did not produce a PKG file"; exit 1; fi; \
		if [ "$$pkg_file" != "$(PKG)" ]; then cp "$$pkg_file" "$(PKG)"; fi; \
	fi
pkg: $(PKG)

clean:
	rm -rf "$(BUILD_DIR)"
