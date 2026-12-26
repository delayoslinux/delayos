CXX ?= g++
WINCXX ?= x86_64-w64-mingw32-g++
CXXFLAGS ?= -std=c++17 -Os -Wall -Wextra -Wpedantic
WINLIBS = -lole32 -luuid -lshell32 -lwintrust -lcrypt32
WINFLAGS = $(CXXFLAGS) -static -municode -s

.PHONY: all check
all: delay-valorant riot-host.exe assets/delayos.png assets/delayos.ico assets/orbit.png

# The portable package already contains these three DelayOS assets.
SHARE = ../../profile/airootfs/usr/share
assets/delayos.png:
	cp $(SHARE)/delayos/logo/delayos-64.png $@
assets/delayos.ico:
	cp $(SHARE)/delayos/logo/delayos.ico $@
assets/orbit.png:
	cp $(SHARE)/wallpapers/DelayOrbit/contents/images_dark/1366x768.png $@

delay-valorant: launcher.cpp status.h
	$(CXX) $(CXXFLAGS) -s $< -o $@ $(shell pkg-config --cflags --libs gtk+-3.0)

riot-host.exe: riot-host.cpp status.h
	$(WINCXX) $(WINFLAGS) -mwindows $< -o $@ $(WINLIBS)

tests/check-host.exe: tests/check-host.cpp riot-host.cpp status.h
	$(WINCXX) $(WINFLAGS) $< -o $@ $(WINLIBS)

check: all tests/check-host.exe
	./delay-valorant --check
	./tests/check-host.exe
	GDK_BACKEND=x11 NO_AT_BRIDGE=1 GTK_USE_PORTAL=0 xvfb-run -a python3 -IB tests/desktop.py
