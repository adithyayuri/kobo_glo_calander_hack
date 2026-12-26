# kobocal Makefile -- Kobo Glo (N613 "kraken") cross build
#
# The defaults assume the koxtoolchain binaries (arm-kobo-linux-gnueabihf-g++,
# arm-kobo-linux-gnueabihf-strip) are on PATH and that build/deps.sh placed
# the dependencies in deps/ (headers under deps/fbink and deps/include).
# Override on the command line or from the environment if your tree is laid
# out differently, e.g.:
#   make CXX=/path/to/arm-kobo-linux-gnueabihf-g++ FBINK=./FBInk DEPS=./deps
#
# Targets:
#   all         device binary `kobocal` (ARM, glibc dynamic, rest static)
#   host        native `kobocal-host` for --render / --check-config
#   host-tests  build and run tests/test_host.cpp
#   package     build kobocal-kobo.zip (build/package.sh)
#   clean

# make predefines CXX=g++; only replace that default, so an environment or
# command-line CXX=... still wins.
ifeq ($(origin CXX),default)
CXX     = arm-kobo-linux-gnueabihf-g++
endif
FBINK   ?= deps/fbink
DEPS    ?= deps
STRIP   ?= arm-kobo-linux-gnueabihf-strip

ARCH     = -march=armv7-a -mtune=cortex-a8 -mfpu=neon -mfloat-abi=hard -mthumb
CXXFLAGS = $(ARCH) -std=c++17 -O2 -ffunction-sections -fdata-sections \
           -Wall -Wextra -Wno-unused-parameter \
           -Wno-missing-field-initializers -Wno-format-truncation \
           -I./src -I$(FBINK) -I$(FBINK)/stb -I$(DEPS)/include \
           -DMBEDTLS_THREADING_C

LDFLAGS  = $(ARCH) -static-libstdc++ -static-libgcc -Wl,--gc-sections

LIBS     = -L$(FBINK)/Release -lfbink \
           -L$(DEPS)/lib -lcurl -lmbedtls -lmbedx509 -lmbedcrypto \
           -leverest -lp256m -lyaml -lexpat -lical -lpthread -lrt -lm

TARGET   = kobocal
SRCS     = $(filter-out src/host_stubs.cpp,$(wildcard src/*.cpp))
OBJS     = $(SRCS:.cpp=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

# -MMD: rebuild when a header changes (stale objects crash in odd ways)
%.o: %.cpp
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

clean:
	rm -f $(OBJS) $(OBJS:.o=.d) $(TARGET) build.log
	rm -rf build/host

# ---------------------------------------------------------------------------
# Native (host) build used for --render, --check-config and host tests.
# It has no FBInk, no network and no ioctls (see src/host_stubs.cpp).
HOST_CXX    ?= g++
HOST_TARGET ?= kobocal-host
HOST_FLAGS  = -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter \
              -Wno-missing-field-initializers -Wno-format-truncation \
              -DHOST_BUILD -I./src -I$(FBINK)/stb -I$(DEPS)/include
HOST_SRCS   = src/main.cpp src/app_state.cpp src/caldav.cpp src/config.cpp \
              src/display_host.cpp src/framebuffer.cpp src/ics.cpp \
              src/log.cpp src/model.cpp src/timeutil.cpp src/ui.cpp \
              src/weather.cpp src/event_editor.cpp src/wifi_panel.cpp \
              src/host_stubs.cpp
HOST_OBJS   = $(HOST_SRCS:src/%.cpp=build/host/%.o)
HOST_LIBS   = -lexpat -lical -lpthread -lm

host: $(HOST_TARGET)

$(HOST_TARGET): $(HOST_OBJS)
	$(HOST_CXX) -o $@ $(HOST_OBJS) $(HOST_LIBS)

build/host/%.o: src/%.cpp
	@mkdir -p build/host
	$(HOST_CXX) $(HOST_FLAGS) -MMD -MP -c -o $@ $<

TEST_OBJS = build/host/test_host.o build/host/config.o build/host/ics.o \
            build/host/model.o build/host/timeutil.o build/host/weather.o \
            build/host/host_stubs.o build/host/log.o

build/host/test_host.o: tests/test_host.cpp
	@mkdir -p build/host
	$(HOST_CXX) $(HOST_FLAGS) -c -o $@ $<

host-tests: $(TEST_OBJS)
	$(HOST_CXX) -o build/host/test_host $(TEST_OBJS) $(HOST_LIBS)
	./build/host/test_host tests/fixtures

# Zip for the root of the Kobo drive (never contains config.yaml).
package: $(TARGET)
	STRIP=$(STRIP) sh build/package.sh "$(TARGET)" "$(CURDIR)/kobocal-kobo.zip"

-include $(OBJS:.o=.d) $(HOST_OBJS:.o=.d)

.PHONY: all clean host host-tests package
