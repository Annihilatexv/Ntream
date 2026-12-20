ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set)
endif
export DEVKITA64 ?= $(DEVKITPRO)/devkitA64
export PATH := $(DEVKITA64)/bin:$(DEVKITPRO)/tools/bin:$(PATH)
ifeq ($(strip $(DEVKITA64)),)
$(error DEVKITA64 is not set)
endif

include $(DEVKITA64)/switch_rules

.DEFAULT_GOAL := all
TARGET := Ntream
BUILD := build
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CXXFLAGS := -O2 -Wall -Wextra -std=c++17 -ffunction-sections $(ARCH) -I$(DEVKITPRO)/libnx/include
LDFLAGS := -specs=$(DEVKITA64)/aarch64-none-elf/lib/switch.specs $(ARCH) -Wl,--gc-sections -L$(DEVKITPRO)/libnx/lib
.PHONY: all clean
all: $(TARGET).nro

$(BUILD)/main.o: app/source/main.cpp
	mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET).elf: $(BUILD)/main.o
	$(CXX) $(LDFLAGS) $^ -lnx -o $@

$(TARGET).nacp:
	nacptool --create "Ntream" "Ntream contributors" "0.0.1" $@

$(TARGET).nro: $(TARGET).elf $(TARGET).nacp
	elf2nro $(TARGET).elf $@ --nacp=$(TARGET).nacp

clean:
	rm -rf $(BUILD) $(TARGET).elf $(TARGET).nacp $(TARGET).nro
