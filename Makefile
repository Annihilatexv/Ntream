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

$(BUILD)/main.o: app/source/main.cpp app/source/ui.hpp app/source/cover.hpp core/include/ntream/http.hpp core/include/ntream/search.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/http.o: core/source/http.cpp core/include/ntream/http.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/search.o: core/source/search.cpp core/include/ntream/search.hpp third_party/nlohmann/json.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/site.o: core/source/site.cpp core/include/ntream/search.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ui.o: app/source/ui.cpp app/source/ui.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/share_link.o: core/source/share_link.cpp core/include/ntream/share_link.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/browser.o: app/source/browser.cpp app/source/browser.hpp core/include/ntream/share_link.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/cover.o: app/source/cover.cpp app/source/cover.hpp core/include/ntream/http.hpp third_party/stb_image.h
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET).elf: $(BUILD)/cover.o $(BUILD)/main.o $(BUILD)/http.o $(BUILD)/search.o $(BUILD)/site.o $(BUILD)/ui.o
	$(CXX) $(LDFLAGS) $^ -lcurl -lwebp $(FREETYPE_LIBS) -lz -lnx -o $@

$(TARGET).nacp: Makefile
	nacptool --create "Ntream" "Ntream contributors" "0.0.18" $@

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp $(wildcard resources/*)
	elf2nro $(TARGET).elf $@ --nacp=$(TARGET).nacp --romfsdir=resources

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).nacp $(TARGET).nro
