# MinGW-w64 and SDL2, for Windows 10 and later.  docker build -t four-swords-windows - < translated/windows.Dockerfile
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates cmake curl g++ g++-mingw-w64-x86-64-posix make ninja-build python3 && rm -rf /var/lib/apt/lists/*
RUN curl -fsSLo /tmp/sdl.tgz https://github.com/libsdl-org/SDL/releases/download/release-2.30.0/SDL2-devel-2.30.0-mingw.tar.gz \
 && echo "d44bd8cd869219f43634a898d7735d0c92d4b2cca129f709dc8b98402b36d5f3  /tmp/sdl.tgz" | sha256sum -c \
 && tar -xzf /tmp/sdl.tgz -C /opt && mv /opt/SDL2-2.30.0/x86_64-w64-mingw32 /opt/sdl2 && rm -r /tmp/sdl.tgz /opt/SDL2-2.30.0
