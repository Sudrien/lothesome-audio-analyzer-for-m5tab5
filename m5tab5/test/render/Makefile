# main/analyzer.c's drawing on a PC: one picture of the screen per view.
#
#   make -C test/render
#
# Needs the Ark12 font's header, which is feckless-graphics-handler's.
# After an idf.py build it is in managed_components; point ARK12
# elsewhere if not. RENDER_LANG=0..6 renders in another language
# (u-lothesome-0013).
# And cmake, for the licences page's list (0036): 0050, feckless-libs'
# feckless_libversions generator, run on its own, into libversions/ here.
#
# SPDX-License-Identifier: MIT

CC    ?= cc
ARK12 ?= ../../managed_components/feckless_graphics_handler/fonts/ark12

CFLAGS  := -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-unused-function \
           -Wno-unused-variable -Wno-unused-parameter \
           -Istub -I../../main -I$(ARK12) -Ilibversions
LDFLAGS := -lm

all: run

LIBV ?= ../../managed_components/feckless_libversions/cmake/libversions.cmake

libversions/libversions.h: $(LIBV) ../../dependencies.lock
	cmake -DROOT=../.. "-DLV_NAME=Lothesome Audio Analyzer" -P $(LIBV)

# u-lothesome-0013: the glyphs and the translations are analyzer.c's own
# now; Ark12 is only ARK12_H, from its header.
MAIN_SRCS := ../../main/glyphs_tab.c ../../main/i18n.c ../../main/i18n_tab.c ../../main/inflate.c

render: render.c stub/stub.h ../../main/analyzer.c ../../main/spectrum.h ../../main/menu.h \
        $(MAIN_SRCS) libversions/libversions.h
	$(CC) $(CFLAGS) -o $@ render.c $(MAIN_SRCS) $(LDFLAGS)

run: render
	./render

clean:
	rm -f render *.ppm
	rm -rf libversions

.PHONY: all run clean
