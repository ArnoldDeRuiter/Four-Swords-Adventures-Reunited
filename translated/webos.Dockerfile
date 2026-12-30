# The webosbrew toolchain for LG TVs: docker build -t four-swords-webos - < translated/webos.Dockerfile
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates cmake curl file ninja-build pkg-config python3 && rm -rf /var/lib/apt/lists/*
RUN curl -fsSLo /tmp/sdk.tgz https://github.com/openlgtv/buildroot-nc4/releases/download/2026.11-webos/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz \
 && echo "6037927d651a0ee7721337af5ee23f015cde5cfac298cd457db9d5f3df6c56f6  /tmp/sdk.tgz" | sha256sum -c \
 && mkdir /opt/webos && tar -xzf /tmp/sdk.tgz -C /opt/webos --strip-components=1 && rm /tmp/sdk.tgz && /opt/webos/relocate-sdk.sh
ENV WEBOS_SDK=/opt/webos
