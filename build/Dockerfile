# Cross-build kobocal inside the koxtoolchain image.
#
#   docker build -f build/Dockerfile -t kobocal-build .
#   docker create --name kobocal-out kobocal-build
#   docker cp kobocal-out:/src/kobocal-kobo.zip .
#   docker rm kobocal-out
#
# The image is pinned by tag; record the digest you built with
# (`docker image inspect --format '{{index .RepoDigests 0}}' kobocal-build`)
# in the release notes.
FROM ghcr.io/koreader/koxtoolchain:kobo-latest

# Tools needed by deps.sh (cmake, git, perl for libical, python3 for packaging).
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake git perl python3 ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . /src

ENV CROSS_TC=arm-kobo-linux-gnueabihf
ENV PATH=/root/x-tools/arm-kobo-linux-gnueabihf/bin:$PATH

# Pin-checked static dependencies (mbedTLS, curl, libyaml, expat, libical,
# nlohmann/json, FBInk). Nothing is downloaded at build time after this.
RUN bash build/deps.sh

# Device build + package zip.
RUN make CXX=arm-kobo-linux-gnueabihf-g++ \
         FBINK=/src/deps-src/FBInk \
         DEPS=/src/deps \
         STRIP=arm-kobo-linux-gnueabihf-strip \
         package

# Optional smoke checks (host build needs expat + libical for the host).
RUN make CXX=g++ FBINK=/src/deps-src/FBInk DEPS=/src/deps host || true
