// KaiCards' own settings (not the decks' options, which are in the
// collection): how cards are shown and the app's look. Kept in settings.txt
// next to the NRO, as "key = value" lines.
#pragma once

#include <stdbool.h>

#define PREFS_ZOOMS 8
#define PREFS_ZOOM_DEFAULT 2  // 100%.

typedef struct {
    bool night;            // Cards in night mode (else in the deck's own colors).
    bool autoplay;         // A side's sounds play when it shows.
    bool show_intervals;   // The next intervals over the answer buttons.
    bool show_counts;      // The cards left, at the top while studying.
    int rollover;          // The hour a study day starts.
    int card_zoom;         // 0 to PREFS_ZOOMS - 1.
    bool clock_24h;
    int accent;            // theme.h's.
    char background[128];  // An image in the Backgrounds folder, "" none.
    int background_blur;   // background.h's.
    char language[64];     // languages.h's id.
    bool update_check;         // Look for a new version once a day.
    long long update_checked;  // When it last looked (seconds since 1970), 0 never.
    char update_tag[32];       // The newer version it found ("v1.1.0"), "" none.
    char last_import[256]; // The last deck file imported, to find it in the list.
} Prefs;

void prefsDefaults(Prefs *p);
// Reads the file over the defaults; unknown keys and bad values are skipped. False if it's there and unreadable.
bool prefsLoad(Prefs *p, const char *file);
bool prefsSave(const Prefs *p, const char *file);
// The card zoom as a percentage.
int prefsZoomPercent(int zoom);
