# Builds the GBA emulator for the Wii U app, as one optimized piece: build-wiiu/emulator.o
# After a change, run "make -j4" here and then build the app.

export DEVKITPRO ?= /opt/devkitpro
export DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
include $(DEVKITPRO)/wut/share/wut_rules

BUILD   := build-wiiu
SOURCES := $(sort $(wildcard src/*.cpp)) # In a fixed order, so that every build comes out the same
OBJECTS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SOURCES))

FLAGS := -std=gnu++17 -g -Ofast -fno-allow-store-data-races -flto $(MACHDEP) -D__WIIU__ -D__WUT__ -ffunction-sections -Wall -Wextra

$(BUILD)/emulator.o: $(OBJECTS)
	$(CXX) $(MACHDEP) -O3 -r -flto -flto-partition=none -flinker-output=nolto-rel -nostdlib $^ -o $@

$(BUILD)/%.o: src/%.cpp
	@mkdir -p $(BUILD)
	$(CXX) -MMD -MP $(FLAGS) -c $< -o $@

-include $(wildcard $(BUILD)/*.d)
