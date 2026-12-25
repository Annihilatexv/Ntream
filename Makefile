ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set)
endif
export DEVKITA64 ?= $(DEVKITPRO)/devkitA64
export PATH := $(DEVKITA64)/bin:$(DEVKITPRO)/tools/bin:$(PATH)
ifeq ($(strip $(DEVKITA64)),)
$(error DEVKITA64 is not set)
endif

ifeq ($(wildcard $(DEVKITPRO)/libnx/switch_rules),)
$(error libnx Switch build rules missing; install switch-dev)
endif
include $(DEVKITPRO)/libnx/switch_rules

.DEFAULT_GOAL := all
TARGET := Ntream
BUILD := build
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CXXFLAGS := -O2 -Wall -Wextra -std=c++17 -ffunction-sections $(ARCH) -I$(DEVKITPRO)/libnx/include -Icore/include -Ithird_party -I$(DEVKITPRO)/portlibs/switch/include/freetype2 -I$(DEVKITPRO)/portlibs/switch/include
FREETYPE_LIBS := $(shell PKG_CONFIG_LIBDIR=$(DEVKITPRO)/portlibs/switch/lib/pkgconfig $(DEVKITPRO)/portlibs/switch/bin/aarch64-none-elf-pkg-config --static --libs freetype2)
LDFLAGS := -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -Wl,--gc-sections -L$(DEVKITPRO)/libnx/lib -L$(DEVKITPRO)/portlibs/switch/lib
.PHONY: all clean
all: $(TARGET).nro

$(BUILD)/main.o: app/source/main.cpp app/source/save_target.hpp app/source/download_ui.hpp app/source/download_format.hpp app/source/nro_install.hpp app/source/package_inspect.hpp app/source/game_install.hpp app/source/ncz_reader.hpp app/source/aes128.hpp app/source/cloud_ui.hpp core/include/ntream/cloud_auth.hpp core/include/ntream/share_save.hpp third_party/qrcodegen/qrcodegen.hpp core/include/ntream/cloud.hpp core/include/ntream/download.hpp app/source/ui.hpp app/source/theme.hpp app/source/settings.hpp app/source/cover.hpp app/source/qr.hpp core/include/ntream/share_link.hpp core/include/ntream/http.hpp core/include/ntream/search.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DNTREAM_SWITCH -c $< -o $@

$(BUILD)/cloud_auth.o: core/source/cloud_auth.cpp core/include/ntream/cloud_auth.hpp third_party/nlohmann/json.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DNTREAM_SWITCH -c $< -o $@

$(BUILD)/qrcodegen.o: third_party/qrcodegen/qrcodegen.cpp third_party/qrcodegen/qrcodegen.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/share_save.o: core/source/share_save.cpp core/include/ntream/share_save.hpp core/include/ntream/cloud.hpp core/include/ntream/cloud_auth.hpp core/include/ntream/share_link.hpp core/include/ntream/download.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/cloud.o: core/source/cloud.cpp core/include/ntream/cloud_auth.hpp core/include/ntream/cloud.hpp core/include/ntream/download.hpp third_party/nlohmann/json.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/download.o: core/source/download.cpp core/include/ntream/download.hpp core/include/ntream/cloud_auth.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DNTREAM_SWITCH -c $< -o $@

$(BUILD)/http.o: core/source/http.cpp core/include/ntream/http.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/search.o: core/source/search.cpp core/include/ntream/search.hpp third_party/nlohmann/json.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/site.o: core/source/site.cpp core/include/ntream/search.hpp core/include/ntream/share_link.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ui.o: app/source/ui.cpp app/source/ui.hpp app/source/theme.hpp app/source/filename_layout.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/share_link.o: core/source/share_link.cpp core/include/ntream/share_link.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/cover.o: app/source/cover.cpp app/source/cover.hpp core/include/ntream/http.hpp third_party/stb_image.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DNTREAM_SWITCH -c $< -o $@

QUIRC_OBJECTS := $(addprefix $(BUILD)/quirc_,$(addsuffix .o,quirc identify decode version_db))
$(BUILD)/quirc_%.o: third_party/quirc/%.c third_party/quirc/quirc.h third_party/quirc/quirc_internal.h
	mkdir -p $(BUILD)
	$(CC) -O2 -std=c99 -ffunction-sections $(ARCH) -Ithird_party/quirc -c $< -o $@

$(BUILD)/qr.o: app/source/qr.cpp app/source/qr.hpp app/source/cover.hpp core/include/ntream/share_link.hpp third_party/quirc/quirc.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET).elf: $(BUILD)/cloud_auth.o $(BUILD)/qrcodegen.o $(BUILD)/cloud.o $(BUILD)/share_save.o $(BUILD)/download.o $(BUILD)/qr.o $(BUILD)/share_link.o $(QUIRC_OBJECTS) $(BUILD)/cover.o $(BUILD)/main.o $(BUILD)/http.o $(BUILD)/search.o $(BUILD)/site.o $(BUILD)/ui.o
	$(CXX) $(LDFLAGS) $^ -lcurl -lwebp $(FREETYPE_LIBS) -lzstd -lz -lm -lnx -o $@

$(TARGET).nacp: Makefile
	nacptool --create "Ntream" "Ntream contributors" "0.0.92" $@

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp $(wildcard resources/*)
	elf2nro $(TARGET).elf $@ --nacp=$(TARGET).nacp --romfsdir=resources

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).nacp $(TARGET).nro
