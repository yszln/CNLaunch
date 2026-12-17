CC      ?= gcc
WINDRES ?= windres
CFLAGS  = -O2 -Wall -municode -mwindows -finput-charset=UTF-8 -fexec-charset=UTF-8
LIBFLAGS = -O2 -Wall -finput-charset=UTF-8 -fexec-charset=UTF-8
LDLIBS  = -lshell32 -lole32 -luser32 -lgdi32 -lshlwapi -luuid -lcomctl32 -ladvapi32
OUT     = build/cnlaunch.exe
LIB     = build/libcnlaunch.a

# build/cnlaunch.exe: standalone program (src/main.c + library source)
$(OUT): src/main.c src/cnlaunch.c src/cnlaunch.h src/pytab.h src/version.h build/app.o
	$(CC) $(CFLAGS) src/main.c src/cnlaunch.c build/app.o -o $@ $(LDLIBS)

# build/libcnlaunch.a: CNLaunch_Run for embedding in another program
$(LIB): src/cnlaunch.c src/cnlaunch.h src/pytab.h src/version.h
	mkdir -p build
	$(CC) $(LIBFLAGS) -c src/cnlaunch.c -o build/cnlaunch.o
	ar rcs $@ build/cnlaunch.o

lib: $(LIB)

build/app.o: src/app.rc src/app.manifest src/version.h assets/icon.ico
	mkdir -p build
	$(WINDRES) -O coff src/app.rc -o $@

clean:
	rm -rf build
.PHONY: clean lib
