#!/bin/bash
# Builds mbedTLS, curl, libyaml, expat, libical and nlohmann/json into ./deps
# from the pinned git submodules under ./third_party, and stages the FBInk
# headers (and, for the device build, the static FBInk library) in ./deps/fbink.
# Usage:  bash build/deps.sh                 (Kobo, arm-kobo-linux-gnueabihf)
#         CROSS_TC=native bash build/deps.sh (host build: headers + native libs)
#
# The submodules must be checked out first:
#   git submodule update --init --recursive
set -euo pipefail

ROOT="$(pwd)"
case "$ROOT" in *" "*) echo "ERROR: run this from a path without spaces (e.g. ~/kobo-cal)"; exit 1;; esac
CROSS_TC="${CROSS_TC:-arm-kobo-linux-gnueabihf}"
PREFIX="$ROOT/deps"
SRC="$ROOT/third_party"
BUILD="$ROOT/deps-build"
JOBS="$(nproc)"
mkdir -p "$PREFIX" "$BUILD"

# Ignore flags left over from sourcing x-compile.sh
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS AR RANLIB NM STRIP CC CXX LD PKG_CONFIG_PATH PKG_CONFIG_LIBDIR

CM=(-DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_PREFIX_PATH="$PREFIX" -DBUILD_SHARED_LIBS=OFF)
if [ "$CROSS_TC" != native ]; then
    if ! command -v "$CROSS_TC-gcc" >/dev/null 2>&1 && [ -d "$HOME/x-tools/$CROSS_TC/bin" ]; then
        export PATH="$HOME/x-tools/$CROSS_TC/bin:$PATH"
    fi
    command -v "$CROSS_TC-gcc" >/dev/null || {
        echo "ERROR: $CROSS_TC-gcc not found (add it to PATH or install the toolchain under ~/x-tools)"
        exit 1
    }
    FLAGS="-march=armv7-a -mtune=cortex-a8 -mfpu=neon -mfloat-abi=hard -mthumb"
    CM+=(-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm
         -DCMAKE_C_COMPILER="$CROSS_TC-gcc" -DCMAKE_CXX_COMPILER="$CROSS_TC-g++"
         -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS"
         -DCMAKE_FIND_ROOT_PATH="$PREFIX"
         -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER)
fi

# Every dependency is a git submodule pinned to one commit. A checkout that
# moved away from the pinned commit stops the build instead of silently
# building different code.
pin() {    # dir name expected-commit
    local got
    if ! got=$(git -C "$1" rev-parse HEAD 2>/dev/null); then
        echo "WARNING: no git metadata in $1; cannot verify pin $3" >&2
        return 0
    fi
    if [ "$got" != "$3" ]; then
        echo "ERROR: $2 is at $got, expected $3 (pin mismatch)" >&2
        exit 1
    fi
}
need() {   # dir name expected-commit
    if [ ! -d "$SRC/$1" ] || [ -z "$(ls -A "$SRC/$1" 2>/dev/null)" ]; then
        echo "ERROR: third_party/$1 is missing. Run: git submodule update --init --recursive" >&2
        exit 1
    fi
    pin "$SRC/$1" "$2" "$3"
}
build() {  # name source-dir cmake-options...
    local name="$1" dir="$2"; shift 2
    echo "=== $name"
    rm -rf "$BUILD/build-$name"
    cmake -S "$dir" -B "$BUILD/build-$name" "${CM[@]}" "$@" >"$BUILD/$name.log" 2>&1 &&
    cmake --build "$BUILD/build-$name" -j"$JOBS" >>"$BUILD/$name.log" 2>&1 &&
    cmake --install "$BUILD/build-$name" >>"$BUILD/$name.log" 2>&1 ||
    { tail -n 40 "$BUILD/$name.log"; echo "ERROR building $name, full log: $BUILD/$name.log"; exit 1; }
}

need mbedtls  mbedtls  82e69999f91126589a28b70dd75b69fbcabe2711
need curl     curl     400fffa90f30c7a2dc762fa33009d24851bd2016
need libyaml  libyaml  2c891fc7a770e8ba2fec34fc6b545c672beb37e6
need expat    expat    4575e52f83e0d6d7bd24939eab8952bbc7bc358f
need libical  libical  57ce34025066935f356fd539e6deb7a7a9952618
need json     json     55f93686c01528224f448c19128836e7df245f72
need FBInk    FBInk    bab62e96716ef978dab52048eb4d1c79a8eecfa7

# Old Kobo kernels have no getrandom(), and mbedTLS then reads /dev/random,
# which can block for a very long time. Use /dev/urandom.
CFG="$SRC/mbedtls/include/mbedtls/mbedtls_config.h"
sed -i 's|^//#define MBEDTLS_PLATFORM_DEV_RANDOM .*|#define MBEDTLS_PLATFORM_DEV_RANDOM "/dev/urandom"|' "$CFG"
grep -q '^#define MBEDTLS_PLATFORM_DEV_RANDOM "/dev/urandom"' "$CFG" ||
    { echo "ERROR: could not set MBEDTLS_PLATFORM_DEV_RANDOM"; exit 1; }

build mbedtls "$SRC/mbedtls" -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
build curl "$SRC/curl" -DCURL_USE_MBEDTLS=ON -DCURL_USE_OPENSSL=OFF -DHTTP_ONLY=ON \
    -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF \
    -DUSE_LIBIDN2=OFF -DUSE_NGHTTP2=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF \
    -DCURL_DISABLE_LDAP=ON
build libyaml "$SRC/libyaml" -DBUILD_TESTING=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
build expat "$SRC/expat/expat" -DEXPAT_SHARED_LIBS=OFF -DEXPAT_BUILD_TOOLS=OFF \
    -DEXPAT_BUILD_EXAMPLES=OFF -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF
build libical "$SRC/libical" -DSTATIC_ONLY=True -DICAL_GLIB=False -DLIBICAL_BUILD_TESTING=False \
    -DWITH_CXX_BINDINGS=False -DCMAKE_DISABLE_FIND_PACKAGE_ICU=True \
    -DCMAKE_DISABLE_FIND_PACKAGE_BerkeleyDB=True -DCMAKE_POLICY_VERSION_MINIMUM=3.5
mkdir -p "$PREFIX/include/nlohmann"
cp "$SRC/json/single_include/nlohmann/json.hpp" "$PREFIX/include/nlohmann/"

# FBInk headers and stb headers are needed by both builds; the static library
# is only built for the device.
mkdir -p "$PREFIX/fbink/Release"
cp "$SRC/FBInk/fbink.h" "$PREFIX/fbink/"
cp "$SRC/FBInk/fbink.h" "$PREFIX/include/"
rm -rf "$PREFIX/fbink/stb"
cp -R "$SRC/FBInk/stb" "$PREFIX/fbink/stb"

# FBInk: static library, Kobo build, minimal + drawing + IMAGE.
# IMAGE=true is mandatory: without FBINK_WITH_IMAGE, fbink_print_raw_data()
# is a stub that returns ENOSYS and draws nothing on screen.
if [ "$CROSS_TC" != native ]; then
    echo "=== FBInk"
    (cd "$SRC/FBInk" && make staticlib CROSS_TC="$CROSS_TC" KOBO=true \
        MINIMAL=true DRAW=true IMAGE=true -j"$JOBS") >"$BUILD/FBInk.log" 2>&1 ||
        { tail -n 40 "$BUILD/FBInk.log"; echo "ERROR building FBInk"; exit 1; }
    cp "$SRC/FBInk/Release/libfbink.a" "$PREFIX/fbink/Release/"
    cp "$SRC/FBInk/Release/libfbink.a" "$PREFIX/lib/"
fi

echo
echo "Done. Headers: $PREFIX/include   Libraries: $PREFIX/lib"
ls "$PREFIX"/lib/*.a 2>/dev/null || true
