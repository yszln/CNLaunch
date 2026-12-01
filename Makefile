CC      ?= gcc
CFLAGS  = -O2 -Wall -municode -mwindows -finput-charset=UTF-8 -fexec-charset=UTF-8
LDLIBS  = -lshell32 -lole32 -luser32 -lgdi32 -lshlwapi -luuid -lcomctl32 -ladvapi32
OUT     = build/cnlaunch.exe

$(OUT): src/cnlaunch.c src/pytab.h src/version.h build/app.o
	$(CC) $(CFLAGS) src/cnlaunch.c build/app.o -o $@ $(LDLIBS)

build/app.o: src/app.rc src/app.manifest src/version.h assets/icon.ico
	@mkdir -p build 2>/dev/null || if not exist build mkdir build
	windres -O coff src/app.rc -o $@

clean:
	-rm -rf build 2>/dev/null || rmdir /s /q build
.PHONY: clean