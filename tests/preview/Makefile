# Renders KaiCards' screens on the PC and checks every touch target, in the
# kaicards-host image:
#   make -C tests/preview
# Writes build/shots/*.png with the made-up decks of ../make_fixtures.py.
CC      ?= gcc
SRC     := ../../source
TP      := ../../third_party
OUT     := build
SQLITE_FLAGS := -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=0 -DSQLITE_TEMP_STORE=3 -DSQLITE_OMIT_LOAD_EXTENSION \
                -DSQLITE_OMIT_WAL -DSQLITE_DEFAULT_MEMSTATUS=0
CFLAGS  := -std=gnu11 -O1 -g -Wall -Wextra -pthread -DKAICARDS_VERSION=\"preview\" \
           -DKAICARDS_IMPORT_FOLDER=\"import\" -I$(SRC) -I$(TP) -I$(TP)/sqlite -I$(OUT)
CORE    := daytime.c fsrs.c cardtypes.c sched.c template.c textbuf.c proto.c collection.c study.c apkg.c kvfs.c \
           cardview.c compat.c soundclip.c codecs_impl.c search.c stats.c prefs.c applog.c \
           syncstore.c syncjson.c syncapply.c syncfile.c syncaddr.c syncrun.c syncmedia.c synchttp.c synczip.c \
           syncprefs.c sha1.c fileio.c net.c update.c
UI_SRC  := gfx.c font.c image_impl.c lang.c languages.c notice.c touch.c kinetic.c input.c util.c approot.c theme.c \
           background.c ui.c ui_common.c ui_buttons.c ui_hit.c ui_notice.c ui_brand.c ui_review.c ui_panels.c ui_browse.c ui_stats.c ui_sync.c \
           app.c app_review.c app_editor.c app_import.c app_panels.c app_browse.c app_stats.c app_sync.c app_update.c

.PHONY: run clean

run: $(OUT)/preview
	rm -rf $(OUT)/home $(OUT)/import $(OUT)/shots && mkdir -p $(OUT)/home $(OUT)/import
	python3 ../make_fixtures.py $(OUT)/import
	rm -rf /tmp/kaicards_preview_server
	SYNC_USER1=kai:secret SYNC_BASE=/tmp/kaicards_preview_server SYNC_HOST=127.0.0.1 SYNC_PORT=28711 \
		python3 -m anki.syncserver > /dev/null 2>&1 & server=$$!; \
	for i in $$(seq 50); do curl -s http://127.0.0.1:28711/health > /dev/null && break; sleep 0.1; done; \
	cd $(OUT) && timeout 300 ./preview shots; result=$$?; kill $$server; exit $$result
	python3 topng.py $(OUT)/shots

$(OUT)/%_ttf.c: ../../data/%.ttf embed.py
	python3 embed.py $< $(OUT) $*_ttf

$(OUT)/%_png.c: ../../data/%.png embed.py
	python3 embed.py $< $(OUT) $*_png

$(OUT)/lang_%_txt.c: ../../data/lang_%.txt embed.py
	python3 embed.py $< $(OUT) lang_$*_txt

EMBED   := $(OUT)/font_regular_ttf.c $(OUT)/font_bold_ttf.c $(OUT)/about_icon_png.c $(OUT)/brand_seal_png.c \
           $(OUT)/brand_word_png.c $(OUT)/lang_es_txt.c

$(OUT)/sqlite3.o: $(TP)/sqlite/sqlite3.c
	@mkdir -p $(OUT)
	$(CC) -O1 -g $(SQLITE_FLAGS) -c $< -o $@

$(OUT)/preview: preview.c host_stubs.c font_system_host.c $(addprefix $(SRC)/,$(CORE) $(UI_SRC)) $(EMBED) $(OUT)/sqlite3.o
	$(CC) $(CFLAGS) preview.c host_stubs.c font_system_host.c $(addprefix $(SRC)/,$(CORE) $(UI_SRC)) $(EMBED) \
		$(OUT)/sqlite3.o -o $@ -lmupdf -lmupdf-third -larchive -ljansson -lzstd -lwebpdecoder -lcurl -lm -pthread

clean:
	rm -rf $(OUT)
