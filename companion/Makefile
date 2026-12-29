# For trying the second screens on a PC. The Android app is in android/, and has its own build.
#
#   make        a console on the PC, without the game: build/four-swords-desk
#   make check  tests the network's two ends against each other
FLAGS   := -std=gnu++20 -O2 -g -fwrapv -Wall
HEADERS := $(wildcard *.h ../handheld/*.h ../gba/src/*.h)
GBA     := $(patsubst ../gba/src/%.cpp,build/gba/%.o,$(wildcard ../gba/src/*.cpp))

all: build/four-swords-desk

build/four-swords-desk: desk/main.cpp $(GBA) $(HEADERS)
	$(CXX) $(FLAGS) $< $(GBA) -o $@ -pthread
build/gba/%.o: ../gba/src/%.cpp $(HEADERS)
	@mkdir -p build/gba
	$(CXX) $(FLAGS) -std=gnu++17 -Ofast -c $< -o $@

# One build finds mistakes with memory, the other between threads
build/check-memory: SANITIZE := -fsanitize=address,undefined
build/check-threads: SANITIZE := -fsanitize=thread
build/check-memory build/check-threads: checks/check.cpp $(HEADERS)
	@mkdir -p build
	$(CXX) $(FLAGS) $(SANITIZE) -fno-sanitize-recover=all $< -o $@ -pthread
memory-%: build/check-memory
	$< $*
threads-%: build/check-threads # Newer kernels place programs where the sanitizer can't work, unless they're told not to
	setarch -R $< $*
check: # The parts at the same time, but the two builds one after the other, as they use the same ports
	$(MAKE) -j7 -Otarget memory-1 memory-2 memory-3 memory-4 memory-5 memory-6 memory-7
	$(MAKE) -j5 -Otarget threads-2 threads-3 threads-4 threads-5 threads-6

clean:
	rm -rf build
.PHONY: all check clean
