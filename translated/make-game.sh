#!/bin/bash
# Makes the game for a PC, Windows, Switch, Switch 2 or LG TV from your own disc:  translated/make-game.sh pc|windows|switch|switch2|webos
# Put your disc (US, .iso or .ciso) in private/disc and gba_bios.bin in private/bios first. What comes out holds the game: keep it to yourself.
set -e
cd "$(dirname "$0")/.."
kind=$1
symbols=2177174b36e85ec5dc99003e4abd05da36df4d84
case $kind in pc | windows | switch | switch2 | webos) ;; *) echo "Which one? $0 pc|windows|switch|switch2|webos"; exit 1 ;; esac
mkdir -p private/disc private/bios
disc=$(find private/disc -maxdepth 1 -iname '*.iso' -o -maxdepth 1 -iname '*.ciso' | head -1)
[ -n "$disc" ] || { echo "Your disc (.iso or .ciso, US release) has to be in private/disc"; exit 1; }
[ -f private/bios/gba_bios.bin ] || { echo "gba_bios.bin has to be in private/bios"; exit 1; }
if [ ! -d private/fsa-decomp ]; then
    git clone -q https://github.com/sh1ftmaker/fsa private/fsa-decomp
    git -C private/fsa-decomp checkout -q $symbols
fi
jobs=${JOBS:-4} # Each can take a few GB
if [ $kind = pc ]; then
    cmake -S translated -B translated/build -DCMAKE_BUILD_TYPE=Release
    cmake --build translated/build -j$jobs --target four-swords
    echo "Done. Start it with:  cd private && ../translated/build/four-swords"
    exit
fi
if [ $kind = windows ]; then
    image=four-swords-windows
    docker image inspect $image > /dev/null 2>&1 || docker build -t $image - < translated/windows.Dockerfile
    docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work/translated $image bash -c "
        cmake -G Ninja -S . -B build-windows -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=/work/translated/windows.cmake && ninja -C build-windows -j$jobs four-swords"
    to=private/windows/four-swords
    mkdir -p $to
    cp translated/build-windows/four-swords.exe private/bios/gba_bios.bin $to/
    [ -n "$(find $to -iname 'game.*iso')" ] || cp "$disc" "$to/game.${disc##*.}"
    echo "Done. Copy the four-swords folder in private/windows to the Windows PC, and start four-swords.exe in it"
    exit
fi
if [ $kind = webos ]; then
    image=four-swords-webos
    docker image inspect $image > /dev/null 2>&1 || docker build -t $image - < translated/webos.Dockerfile
    to=private/usb-webos/four-swords
    mkdir -p $to
    docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work/translated $image bash -c "
        cmake -G Ninja -S . -B build-webos -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=/work/translated/webos.cmake && ninja -C build-webos -j$jobs four-swords &&
        python3 -I make-ipk.py build-webos ../$to/four-swords.ipk"
    cp private/bios/gba_bios.bin $to/
    [ -n "$(find $to -iname 'game.*iso')" ] || cp "$disc" "$to/game.${disc##*.}"
    echo "Done. Copy the four-swords folder in private/usb-webos to a USB stick, and install the .ipk in it on the TV"
    exit
fi
if [ $kind = switch ]; then
    image=devkitpro/devkita64 build=build-switch begin=true toolchain=/opt/devkitpro/cmake/Switch.cmake
else
    image=four-swords-switch2 build=build-switch2 begin="source /opt/devkitpro/switch2vars.sh" toolchain=/opt/devkitpro/libounce/cmake/Switch2.cmake
    docker image inspect $image > /dev/null 2>&1 || docker build -t $image - < translated/switch2.Dockerfile
fi
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work/translated $image bash -c "
    $begin
    cmake -G Ninja -S . -B $build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$toolchain && ninja -C $build -j$jobs four-swords four-swords_nro"
to=private/sd-card-$kind/switch/four-swords
mkdir -p $to
cp translated/$build/four-swords.nro private/bios/gba_bios.bin $to/
[ -n "$(find $to -iname 'game.*iso')" ] || cp "$disc" "$to/game.${disc##*.}"
echo "Done. Copy the switch folder in private/sd-card-$kind to the SD card"
