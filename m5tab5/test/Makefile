# Host tests for main/spectrum.h, 0036, main/menu.h and, u-lothesome-0013,
# main/i18n.c over the committed table, with tools/i18n.py check.
#
#   make -C test
#
# SPDX-License-Identifier: MIT

CC ?= cc

CFLAGS  := -std=c11 -g -O1 -Wall -Wextra -Werror \
           -fsanitize=address,undefined -fno-sanitize-recover=all \
           -fno-omit-frame-pointer -I../main
LDFLAGS := -fsanitize=address,undefined -lm

all: run

menutest: menutest.c ../main/menu.h
	$(CC) $(CFLAGS) -o $@ menutest.c $(LDFLAGS)

spectrumtest: spectrumtest.c ../main/spectrum.h ../main/monoring.h ../main/landmap.h
	$(CC) $(CFLAGS) -o $@ spectrumtest.c $(LDFLAGS)

# u-lothesome-0013: inflate.c is Errant Moving Map's, -Werror-clean there
i18ntest: i18ntest.c ../main/i18n.c ../main/i18n_tab.c ../main/inflate.c ../main/i18n.h
	$(CC) $(CFLAGS) -o $@ i18ntest.c ../main/i18n.c ../main/i18n_tab.c ../main/inflate.c $(LDFLAGS)

run: spectrumtest menutest i18ntest
	python3 -I ../tools/i18n.py check
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 ./spectrumtest
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 ./menutest
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 ./i18ntest

clean:
	rm -f spectrumtest menutest i18ntest

.PHONY: all run clean
