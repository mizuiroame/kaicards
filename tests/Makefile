# Host builds of the tests, with sanitizers, in the kaicards-host image.
#   make -C tests run        unit tests (with the real Anki files of make_fixtures.py)
#   make -C tests coverage   the same, then line coverage per file
CC      ?= gcc
SRC     := ../source
TP      := ../third_party
SAN     := -fsanitize=address,undefined -fno-omit-frame-pointer
# SQLite as on the console: KaiCards' own VFS (kvfs.c), no threads, temporary tables in memory.
SQLITE_FLAGS := -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=0 -DSQLITE_TEMP_STORE=3 -DSQLITE_OMIT_LOAD_EXTENSION \
                -DSQLITE_OMIT_WAL -DSQLITE_DEFAULT_MEMSTATUS=0
CFLAGS  := -DKAICARDS_VERSION=\"test\" -std=gnu11 -g -O1 -Wall -Wextra -fwrapv -pthread -I$(SRC) -I$(TP) -I$(TP)/sqlite $(SAN)
LDFLAGS := $(SAN) -pthread -lmupdf -lmupdf-third -larchive -ljansson -lzstd -lwebpdecoder -lcurl -lm
OBJDIR  := build

SYNC    := syncstore.c syncjson.c syncapply.c syncfile.c syncaddr.c syncrun.c syncmedia.c synchttp.c synczip.c sha1.c fileio.c net.c util.c lang.c syncprefs.c update.c updaterelease.c
TESTED  := daytime.c fsrs.c cardtypes.c sched.c template.c textbuf.c proto.c collection.c study.c apkg.c kvfs.c cardview.c compat.c soundclip.c codecs_impl.c applog.c stats.c $(SYNC)
TESTS   := test_main.c test_core.c test_collection.c test_cardview.c test_syncparts.c test_stats.c test_webp.c

NOASLR  := setarch $$(uname -m) -R

.PHONY: sync stats fuzzwebp run coverage clean fixtures

run: $(OBJDIR)/test_main fixtures
	rm -rf /tmp/kaicards_test && mkdir -p /tmp/kaicards_test
	cd $(OBJDIR) && $(NOASLR) ./test_main

fixtures: $(OBJDIR)/fixtures/latest.apkg

$(OBJDIR)/fixtures/latest.apkg: make_fixtures.py
	@mkdir -p $(OBJDIR)/fixtures
	python3 make_fixtures.py $(OBJDIR)/fixtures

coverage: run
	cd $(OBJDIR) && gcov -n *.gcda 2>/dev/null | grep -A1 "File '.*source/" | grep -v "^--"

$(OBJDIR)/sqlite3.o: $(TP)/sqlite/sqlite3.c
	@mkdir -p $(OBJDIR)
	$(CC) -O1 -g $(SQLITE_FLAGS) -c $< -o $@

$(OBJDIR)/test_main: $(TESTS) check.h $(addprefix $(SRC)/,$(TESTED)) $(OBJDIR)/sqlite3.o
	@mkdir -p $(OBJDIR)
	cd $(OBJDIR) && $(CC) $(CFLAGS) --coverage -I../$(SRC) -I../$(TP) -I../$(TP)/sqlite \
		$(addprefix ../,$(TESTS)) $(addprefix ../$(SRC)/,$(TESTED)) sqlite3.o \
		-o test_main $(LDFLAGS) --coverage

# Against a real Anki sync server (the anki library's), with Anki's own library as the other device.
sync: $(OBJDIR)/sync_cli fixtures
	python3 test_sync.py $(OBJDIR)/sync_cli $(OBJDIR)/fixtures

$(OBJDIR)/sync_cli: sync_cli.c $(addprefix $(SRC)/,$(TESTED)) $(OBJDIR)/sqlite3.o
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) sync_cli.c $(addprefix $(SRC)/,$(TESTED)) $(OBJDIR)/sqlite3.o -Wl,--wrap=fopen -o $@ $(LDFLAGS)

# The Stats tab's numbers against Anki's own graphs, of a made-up collection with two years of history.
stats: $(OBJDIR)/stats_cli
	python3 test_stats.py $(OBJDIR)/stats_cli

$(OBJDIR)/stats_cli: stats_cli.c $(addprefix $(SRC)/,$(TESTED)) $(OBJDIR)/sqlite3.o
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) stats_cli.c $(addprefix $(SRC)/,$(TESTED)) $(OBJDIR)/sqlite3.o -o $@ $(LDFLAGS)

# Random damage to WebP pictures, with libwebp built under the sanitizers too (its source is in the image).
WEBPDIR := /usr/local/src/libwebp
WEBPSRC := $(wildcard $(WEBPDIR)/src/dec/*.c $(WEBPDIR)/src/utils/*.c $(WEBPDIR)/src/dsp/*.c $(WEBPDIR)/src/enc/*.c $(WEBPDIR)/sharpyuv/*.c)
fuzzwebp: fuzz_webp.c
	@mkdir -p $(OBJDIR)
	$(CC) -O1 -g $(SAN) -I$(WEBPDIR) -I$(WEBPDIR)/src -msse4.1 fuzz_webp.c $(WEBPSRC) -o $(OBJDIR)/fuzz_webp -lm -pthread
	$(NOASLR) $(OBJDIR)/fuzz_webp $(or $(SECONDS),120)

clean:
	rm -rf $(OBJDIR)

# Timing on a big made-up deck (not part of run): make perf
$(OBJDIR)/big.apkg: make_big_deck.py
	@mkdir -p $(OBJDIR)
	python3 make_big_deck.py $@ 10000 2000

perf: $(OBJDIR)/big.apkg $(OBJDIR)/sqlite3.o
	cd $(OBJDIR) && $(CC) -O2 -g -std=gnu11 -I../$(SRC) -I../$(TP) -I../$(TP)/sqlite -DKAICARDS_VERSION=\"test\" ../perf.c \
		$(addprefix ../$(SRC)/,$(TESTED) search.c) \
		sqlite3.o -o perf -lmupdf -lmupdf-third -larchive -ljansson -lzstd -lwebpdecoder -lcurl -lm -pthread && ./perf big.apkg
