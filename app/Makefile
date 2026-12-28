# Builds the Wii U app.
#
#   make            the app for playing:      build/play/four-swords.wuhb
#   make CHECK=1    the app with extra tests: build/check/four-swords.wuhb
#   make page       the setup page that makes the app from someone's own disc: ../private/setup/four-swords-setup.html
#
# It needs devkitPro with devkitPPC, wut and devkitARM, makerom, and fsa-decomp, already built, in ../private/fsa-decomp.

export DEVKITPRO ?= /opt/devkitpro
export DEVKITPPC ?= $(DEVKITPRO)/devkitPPC

APP_NAME       := Four Swords Adventures: Reunited
APP_SHORTNAME  := FSA: Reunited
APP_AUTHOR     := PiersonMD
# Pictures from the game stay private, so without them the app has none. The setup page makes them from the disc
APP_ICON       := $(wildcard ../private/art/icon.png)
APP_TV_SPLASH  := $(wildcard ../private/art/tv.png)
APP_DRC_SPLASH := $(wildcard ../private/art/gamepad.png)
include $(DEVKITPRO)/wut/share/wut_rules

BUILD     := build/$(if $(CHECK),check,play)$(if $(SHARE_FROM),-share$(SHARE_FROM))$(if $(RADIO),-radio$(RADIO))
APP       := $(BUILD)/four-swords
DECOMP    := ../private/fsa-decomp
GAME_CODE := ../private/game-code/original
PAGE      := ../private/setup/four-swords-setup.html
EMULATOR  := ../gba/build-wiiu/emulator.o

FOLDERS := $(wildcard source/*)
HEADERS := $(wildcard source/*/*.h ../handheld/*.h) $(BUILD)/game.h
OBJECTS := $(addprefix $(BUILD)/,game.o switch.o main.o interrupts.o disc.o unused.o log.o report.o crash.o test-script.o \
    commands.o maps.o draw.o draw-start.o batches.o soft-layers.o two-in-one.o copies.o small-picture.o textures.o kept-vertices.o tv.o letters.o screen.o gx_vertex.o movies.o sound.o sound-chip.o gba-sound.o card.o players.o handhelds.o tv-packer.o drawn-packer.o ports.o adapter.o menu.o rumble.o choices.o gba.o) $(EMULATOR)
VPATH   := $(FOLDERS)
$(shell mkdir -p $(BUILD))

INCLUDES := $(addprefix -I,$(FOLDERS)) -I$(BUILD) -I$(WUT_ROOT)/include
FLAGS    := -g $(MACHDEP) -D__WIIU__ -D__WUT__ $(if $(CHECK),-DCHECK_PICTURES) $(if $(SHARE_FROM),-DSHARE_FROM=$(SHARE_FROM)) $(if $(RADIO),-DRADIO=$(RADIO))
CFLAGS   := -O2 $(FLAGS) $(INCLUDES)
CXXFLAGS := -O2 -fwrapv -Wall $(FLAGS) $(INCLUDES)
LDFLAGS  := -g $(MACHDEP) $(RPXSPECS) -L$(WUT_ROOT)/lib

.PHONY: all page
.DEFAULT_GOAL := all
.PRECIOUS: %.rpx
all: $(APP).wuhb
	python3 -I checks/packed.py $(APP).wuhb $(APP).rpx
	python3 -I checks/aligned.py $(APP).elf

page: all
	python3 -I ../setup/make_setup_page.py $(APP).rpx $(DECOMP)/orig/G4SE01/sys/main.dol $(PAGE)

$(APP).elf: $(OBJECTS)
	$(CXX) $(LDFLAGS) $^ -lwut -o $@

$(BUILD)/%.o: %.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(BUILD)/%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/%.o: %.s
	$(CC) $(MACHDEP) -Wa,-mgekko -c $< -o $@

# It packs 30 pictures a second in the time the GBAs leave
$(BUILD)/tv-packer.o: CXXFLAGS += -O3

# The part that runs the GBAs is optimized like the emulator, and uses its headers
$(BUILD)/gba.o: gba.cpp $(HEADERS) $(wildcard ../gba/src/*.h)
	$(CXX) -Ofast -Wall -fno-allow-store-data-races -ffunction-sections $(FLAGS) $(INCLUDES) -I../gba/src \
		-c $< -o $@

# The game's own code, with the functions in replaced-functions.txt sent to ours
$(BUILD)/game.h: $(BUILD)/game.o ;
$(BUILD)/game.o: replaced-functions.txt ../setup/embed.py ../setup/elf.py $(GAME_CODE)/game.elf
	python3 -I ../setup/embed.py $(GAME_CODE) $@ $$(cat replaced-functions.txt) $(if $(CHECK),GXBegin)

# Made once, from the disc's program as fsa-decomp splits it up
$(GAME_CODE)/game.elf:
	python3 -I ../setup/relink.py $(DECOMP) $(GAME_CODE)

$(EMULATOR):
	$(MAKE) -C ../gba

# The one shader that isn't made while playing
$(BUILD)/gx_vertex.o: gx_vertex.gsh
	printf '.section .rodata\n.global gx_vertex_gsh\n.balign 32\ngx_vertex_gsh: .incbin "$<"\n' | $(CC) $(MACHDEP) -x assembler -c - -o $@
# The letters of the options menu and the messages, from setup/make_letters.py
$(BUILD)/letters.o: letters.bin
	printf '.section .rodata\n.global letterFile\n.balign 32\nletterFile: .incbin "$<"\n' | $(CC) $(MACHDEP) -x assembler -c - -o $@
