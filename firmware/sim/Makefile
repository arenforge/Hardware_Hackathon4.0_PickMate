# Laptop build of the PickMate core: tests and a simulator that serves the real web app.
#   make test        run the tests
#   make sim         build ./pickmate-sim
#   make run         start the simulator on http://localhost:8080 (stock and settings are kept in pickmate.dat)
#   make wasm        rebuild the in-browser demo (needs clang, wasm-ld and wasi-libc)
#   make lcd-preview draw the board's LCD screens to lcd-*.ppm image files
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -D_DEFAULT_SOURCE
CORE     = ../components/pm_core
SRC      = $(CORE)/pm_core.c $(CORE)/pm_api.c $(CORE)/pm_json.c sim_hal.c sim_api.c
INC      = -I$(CORE)/include -I$(CORE)

test: test_core
	./test_core

test_core: test_core.c $(SRC) $(CORE)/include/pm_core.h $(CORE)/pm_internal.h sim_hal.h
	$(CC) $(CFLAGS) $(INC) -o $@ test_core.c $(SRC)

sim: pickmate-sim
pickmate-sim: sim_main.c $(SRC) $(CORE)/include/pm_core.h $(CORE)/pm_internal.h sim_hal.h
	$(CC) $(CFLAGS) $(INC) -o $@ sim_main.c $(SRC)

run: pickmate-sim
	./pickmate-sim --web ../../webapp --port 8080 --state pickmate.dat

# The browser demo: the same C files as WebAssembly, written into the web app as one JavaScript file.
WASM_CC ?= clang
WASM_FLAGS = --target=wasm32-wasi --sysroot=/usr -Os -mexec-model=reactor -Wl,--strip-all -Wl,--gc-sections
wasm: pickmate-core.wasm
	python3 ../../tools/wasm_to_js.py pickmate-core.wasm ../../webapp/js/core.wasm.js
pickmate-core.wasm: wasm_main.c $(SRC) $(CORE)/include/pm_core.h $(CORE)/pm_internal.h sim_hal.h
	$(WASM_CC) $(WASM_FLAGS) $(INC) -o $@ wasm_main.c $(SRC)

lcd-preview: lcd_preview.c ../main/lcd_screen.c ../main/lcd_screen.h ../main/lcd_font.h
	$(CC) $(CFLAGS) $(INC) -I../main -o lcd_preview lcd_preview.c ../main/lcd_screen.c
	./lcd_preview

clean:
	rm -f test_core pickmate-sim pickmate-core.wasm lcd_preview lcd-*.ppm

.PHONY: test sim run wasm lcd-preview clean
