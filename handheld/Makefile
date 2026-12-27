# Builds the app for a Nintendo 3DS: build/four-swords-companion.cia for its HOME Menu, and .3dsx for the Homebrew Launcher.
# The .cia needs makerom (github.com/3DSGuy/Project_CTR). draw-art.py drew the icon, banner and title
export DEVKITPRO ?= /opt/devkitpro
COMPILER := $(DEVKITPRO)/devkitARM/bin/arm-none-eabi-g++
TOOLS    := $(DEVKITPRO)/tools/bin
FLAGS    := -O3 -fwrapv -Wall -std=gnu++20 -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations -ffunction-sections -D__3DS__
APP      := build/four-swords-companion
MAKEROM  ?= makerom

all: $(APP).3dsx $(APP).cia

$(APP).elf: main.cpp show-tv.h link.h screen.h sound.h music.h tv.h packer.h picture.h paper.h letters.bin title.bin icon.png
	@mkdir -p build
	printf '.section .rodata\n.global letterFile, titleFile\n.balign 4\nletterFile: .incbin "letters.bin"\n.balign 4\ntitleFile: .incbin "title.bin"\n' > build/art.s
	$(COMPILER) $(FLAGS) -I$(DEVKITPRO)/libctru/include $< build/art.s -o $@ -specs=3dsx.specs -L$(DEVKITPRO)/libctru/lib -lctru -lm
	$(TOOLS)/smdhtool --create "Four Swords Adventures: Companion" "Your GBA and the TV picture, from the game on the Wii U" "PiersonMD" \
		icon.png $(APP).smdh
$(APP).3dsx: $(APP).elf
	$(TOOLS)/3dsxtool $< $@ --smdh=$(APP).smdh
$(APP).cia: $(APP).elf companion.rsf banner.bin
	cp $< build/for-cia.elf
	$(DEVKITPRO)/devkitARM/bin/arm-none-eabi-strip build/for-cia.elf
	$(MAKEROM) -f cia -target t -rsf companion.rsf -elf build/for-cia.elf -icon $(APP).smdh -banner banner.bin -o $@

clean:
	rm -rf build
.PHONY: all clean
