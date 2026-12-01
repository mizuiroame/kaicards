// KaiCards' screens. Only drawing: what input does is in app*.c.
#pragma once

#include <stdint.h>

#include "app.h"
#include "gfx.h"

void uiDraw(App *app, uint64_t now_ns);

// Shared between ui*.c files.
void uiDrawTopBar(App *app, bool tabs);
void uiDrawReview(App *app, uint64_t now_ns);
void uiDrawPreview(App *app);
void uiDrawEditor(App *app);
void uiDrawBrowse(App *app);
void uiDrawStats(App *app);
void uiDrawRowsPanel(App *app, bool options);
void uiDrawPick(App *app);
void uiDrawSyncing(App *app, uint64_t now_ns);
void uiDrawSyncChoose(App *app);
// A count in its color, or a faint 0.
int uiDrawCount(int x, float cy, int count, Color color, bool bold);
// A pill button with a console button's badge: where it ends.
void uiDrawPillButton(int x, int y, int w, int h, const char *key, const char *label, Color bg, Color fg, bool on);
