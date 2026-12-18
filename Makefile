CXX := i686-w64-mingw32-g++
CXXFLAGS := -O2 -Wall -shared -static -static-libgcc -static-libstdc++ -Wl,--enable-stdcall-fixup
LDFLAGS := -lws2_32 -liphlpapi

.PHONY: all clean dist

all: dinput8.dll

dinput8.dll: src/dinput8_proxy.cpp src/dinput8.def
	$(CXX) $(CXXFLAGS) -o $@ src/dinput8_proxy.cpp src/dinput8.def $(LDFLAGS)

clean:
	rm -f dinput8.dll nba2k14-lan-multiplayer-*.zip
