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
CXXFLAGS := -O2 -Wall -Wextra -std=c++17 -ffunction-sections $(ARCH) -I$(DEVKITPRO)/libnx/include -Icore/include -I$(DEVKITPRO)/portlibs/switch/include
LDFLAGS := -specs=$(DEVKITPRO)/libnx/switch.specs $(ARCH) -Wl,--gc-sections -L$(DEVKITPRO)/libnx/lib -L$(DEVKITPRO)/portlibs/switch/lib
.PHONY: all clean
all: $(TARGET).nro

$(BUILD)/main.o: app/source/main.cpp core/include/ntream/http.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/http.o: core/source/http.cpp core/include/ntream/http.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET).elf: $(BUILD)/main.o $(BUILD)/http.o
	$(CXX) $(LDFLAGS) $^ -lcurl -lz -lnx -o $@

$(TARGET).nacp: Makefile
	nacptool --create "Ntream" "Ntream contributors" "0.0.3" $@

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp
	elf2nro $(TARGET).elf $@ --nacp=$(TARGET).nacp

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).nacp $(TARGET).nro
