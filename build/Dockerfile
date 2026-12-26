# Cross-build kobocal inside a self-contained Ubuntu image.
#
# Check out the submodules first, then:
#   git submodule update --init --recursive
#   docker build -f build/Dockerfile -t kobocal-build .
#   docker create --name kobocal-out kobocal-build
#   docker cp kobocal-out:/src/kobocal-kobo.zip .
#   docker rm kobocal-out
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake git perl python3 ca-certificates curl \
        zstd zip file binutils \
    && rm -rf /var/lib/apt/lists/*

# Pinned prebuilt Kobo toolchain from koxtoolchain (same release as CI).
RUN curl -fsSL -o /tmp/kobo.tar.zst \
        https://github.com/koreader/koxtoolchain/releases/download/2026.08/kobo.tar.zst \
    && echo "326dd2a2a5ca371073c4ebc783d578f93f4122d83c46b84ec85b9e3ed5ff2305  /tmp/kobo.tar.zst" | sha256sum -c - \
    && tar --zstd -xf /tmp/kobo.tar.zst -C /root \
    && rm -f /tmp/kobo.tar.zst

ENV PATH=/root/x-tools/arm-kobo-linux-gnueabihf/bin:$PATH

WORKDIR /src
COPY . /src

# Build the pinned dependencies from third_party/, then the binary and the
# deployment zip.
RUN bash build/deps.sh
RUN make -j"$(nproc)" package
