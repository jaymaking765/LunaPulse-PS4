# LunaPulse PS4 homebrew build
# Requires the OpenOrbis PS4 Toolchain and LibOrbisPkg.

APP_NAME       := LunaPulse
TITLE          := LunaPulse
TITLE_ID       := LUNA00001
APP_VERSION    := 1.00
CONTENT_ID     := IV0000-LUNA00001_00-LUNAPULSE000000

ROOT           := $(CURDIR)
BUILD_DIR      := $(ROOT)/build
STAGE_DIR      := $(BUILD_DIR)/stage
OBJ_DIR        := $(BUILD_DIR)/obj
ASSET_SOURCE   := $(ROOT)/web
ASSET_STAGE    := $(STAGE_DIR)/assets
SCE_SYS_STAGE  := $(STAGE_DIR)/sce_sys

TOOLCHAIN      := $(OO_PS4_TOOLCHAIN)
BIN_DIR        := $(TOOLCHAIN)/bin/linux
CC             := $(BIN_DIR)/clang
LD             := $(BIN_DIR)/ld.lld
CREATE_FSELF   := $(BIN_DIR)/create-fself
CREATE_GP4     := $(BIN_DIR)/create-gp4
PKG_TOOL       := $(BIN_DIR)/PkgTool.Core

SOURCE         := src/main.c
OBJECT         := $(OBJ_DIR)/main.o
ELF            := $(BUILD_DIR)/$(APP_NAME).elf
OELF           := $(BUILD_DIR)/$(APP_NAME).oelf
EBOOT          := $(STAGE_DIR)/eboot.bin
PARAM_SFO      := $(SCE_SYS_STAGE)/param.sfo
GP4            := $(BUILD_DIR)/$(APP_NAME).gp4
PKG            := $(BUILD_DIR)/$(APP_NAME).pkg

# These are the standard OpenOrbis startup and system libraries used by
# the native sample. The UI/runtime implementation is supplied by later files.
PS4_LIBS       := -lc -lkernel -lc++ -lSceUserService -lSceVideoOut -lScePad -lSceSysmodule
CFLAGS         := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -Wall -Wextra -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include
LDFLAGS        := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(PS4_LIBS) $(TOOLCHAIN)/lib/crt1.o

.PHONY: all pkg clean check-tools stage-assets package

all: pkg

pkg: $(PKG)

check-tools:
	@test -n "$(TOOLCHAIN)" || { echo "OO_PS4_TOOLCHAIN is not set"; exit 1; }
	@test -x "$(CC)" || { echo "Missing OpenOrbis clang: $(CC)"; exit 1; }
	@test -x "$(LD)" || { echo "Missing OpenOrbis linker: $(LD)"; exit 1; }
	@test -x "$(CREATE_FSELF)" || { echo "Missing create-fself: $(CREATE_FSELF)"; exit 1; }
	@test -x "$(CREATE_GP4)" || { echo "Missing create-gp4: $(CREATE_GP4)"; exit 1; }
	@test -x "$(PKG_TOOL)" || { echo "Missing LibOrbisPkg PkgTool.Core: $(PKG_TOOL)"; exit 1; }

$(OBJ_DIR):
	@mkdir -p "$@"

$(BUILD_DIR):
	@mkdir -p "$@"

$(OBJECT): $(SOURCE) | $(OBJ_DIR) check-tools
	$(CC) $(CFLAGS) -c "$<" -o "$@"

$(ELF): $(OBJECT) | $(BUILD_DIR) check-tools
	$(LD) $(LDFLAGS) -o "$@" "$<"

$(EBOOT): $(ELF) | check-tools
	@mkdir -p "$(STAGE_DIR)"
	$(CREATE_FSELF) -in="$(ELF)" -out="$(OELF)" --eboot "$@" --paid 0x3800000000000011

$(PARAM_SFO): | check-tools
	@mkdir -p "$(SCE_SYS_STAGE)"
	$(PKG_TOOL) sfo_new "$@"
	$(PKG_TOOL) sfo_setentry "$@" APP_TYPE --type Integer --maxsize 4 --value 1
	$(PKG_TOOL) sfo_setentry "$@" APP_VER --type Utf8 --maxsize 8 --value "$(APP_VERSION)"
	$(PKG_TOOL) sfo_setentry "$@" ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" CATEGORY --type Utf8 --maxsize 4 --value "gd"
	$(PKG_TOOL) sfo_setentry "$@" CONTENT_ID --type Utf8 --maxsize 48 --value "$(CONTENT_ID)"
	$(PKG_TOOL) sfo_setentry "$@" DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(PKG_TOOL) sfo_setentry "$@" TITLE --type Utf8 --maxsize 128 --value "$(TITLE)"
	$(PKG_TOOL) sfo_setentry "$@" TITLE_ID --type Utf8 --maxsize 12 --value "$(TITLE_ID)"
	$(PKG_TOOL) sfo_setentry "$@" VERSION --type Utf8 --maxsize 8 --value "$(APP_VERSION)"

stage-assets: $(EBOOT) $(PARAM_SFO)
	@test -f "$(ASSET_SOURCE)/index.html" || { echo "Missing web/index.html"; exit 1; }
	@test -f "$(ROOT)/sce_sys/icon0.png" || { echo "Missing sce_sys/icon0.png"; exit 1; }
	@test -f "$(ROOT)/sce_sys/pic0.png" || { echo "Missing sce_sys/pic0.png"; exit 1; }
	@mkdir -p "$(ASSET_STAGE)" "$(SCE_SYS_STAGE)"
	@cp -R "$(ASSET_SOURCE)/." "$(ASSET_STAGE)/"
	@cp "$(ROOT)/sce_sys/icon0.png" "$(SCE_SYS_STAGE)/icon0.png"
	@cp "$(ROOT)/sce_sys/pic0.png" "$(SCE_SYS_STAGE)/pic0.png"
	@cp "$(EBOOT)" "$(STAGE_DIR)/eboot.bin"

$(GP4): stage-assets
	@mkdir -p "$(BUILD_DIR)"
	@cd "$(STAGE_DIR)" && "$(CREATE_GP4)" -out "$(GP4)" --content-id="$(CONTENT_ID)" --files "$$(find . -type f -printf '%P ' | sort)"

$(PKG): $(GP4) | check-tools
	@mkdir -p "$(BUILD_DIR)"
	"$(PKG_TOOL)" pkg_build "$(GP4)" "$(BUILD_DIR)"
	@pkg_file="$(find "$(BUILD_DIR)" -maxdepth 1 -type f -name '*.pkg' ! -name '$(APP_NAME).pkg' -print -quit)"; \
	if [[ -z "$pkg_file" || ! -s "$pkg_file" ]]; then echo "LibOrbisPkg did not produce a PKG"; exit 1; fi; \
	cp "$pkg_file" "$@"

package: pkg

clean:
	rm -rf "$(BUILD_DIR)"
