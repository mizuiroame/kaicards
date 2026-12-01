// SPDX-License-Identifier: AGPL-3.0-or-later
#include "syncjson.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "daytime.h"
#include "sqlite3.h"
#include "syncstore.h"

#define DUE_IS_TIME 1000000000  // A due from here on is seconds since 1970, not a day.
#define SAME 0.00005f           // Two settings this close are the same one, kept with fewer digits.

// What Anki gives a new note type, deck and preset (written by anki 26.9.4).
static const char *const NEW_NOTETYPE =
    "{\"did\":null,\"latexPre\":\"\\\\documentclass[12pt]{article}\\n\\\\special{papersize=3in,5in}\\n"
    "\\\\usepackage[utf8]{inputenc}\\n\\\\usepackage{amssymb,amsmath}\\n\\\\pagestyle{empty}\\n"
    "\\\\setlength{\\\\parindent}{0in}\\n\\\\begin{document}\\n\",\"latexPost\":\"\\\\end{document}\","
    "\"latexsvg\":false,\"req\":[],\"tags\":[],\"vers\":[]}";
static const char *const NEW_FIELD =
    "{\"sticky\":false,\"rtl\":false,\"font\":\"Arial\",\"size\":20,\"description\":\"\",\"media\":[]}";
static const char *const NEW_TEMPLATE = "{\"bqfmt\":\"\",\"bafmt\":\"\",\"did\":null,\"bfont\":\"\",\"bsize\":0}";
static const char *const NEW_DECK =
    "{\"lrnToday\":[0,0],\"revToday\":[0,0],\"newToday\":[0,0],\"timeToday\":[0,0],\"collapsed\":false,"
    "\"browserCollapsed\":true,\"desc\":\"\",\"dyn\":0,\"conf\":1,\"extendNew\":0,\"extendRev\":0}";
static const char *const NEW_PRESET =
    "{\"maxTaken\":60,\"autoplay\":true,\"timer\":0,\"replayq\":true,"
    "\"new\":{\"bury\":false,\"delays\":[1.0,10.0],\"initialFactor\":2500,\"ints\":[1,4,0],\"order\":1,\"perDay\":20},"
    "\"rev\":{\"bury\":false,\"ease4\":1.3,\"ivlFct\":1.0,\"maxIvl\":36500,\"perDay\":200,\"hardFactor\":1.2},"
    "\"lapse\":{\"delays\":[10.0],\"leechAction\":1,\"leechFails\":8,\"minInt\":1,\"mult\":0.0},"
    "\"dyn\":false,\"newMix\":0,\"newPerDayMinimum\":0,\"interdayLearningMix\":0,\"reviewOrder\":0,"
    "\"newSortOrder\":0,\"newGatherPriority\":0,\"buryInterdayLearning\":false,\"fsrsWeights\":[],\"fsrsParams5\":[],"
    "\"fsrsParams6\":[],\"desiredRetention\":0.9,\"ignoreRevlogsBeforeDate\":\"\","
    "\"easyDaysPercentages\":[1.0,1.0,1.0,1.0,1.0,1.0,1.0],\"stopTimerOnAnswer\":false,"
    "\"secondsToShowQuestion\":0.0,\"secondsToShowAnswer\":0.0,\"questionAction\":0,\"answerAction\":0,"
    "\"waitForAudio\":true,\"sm2Retention\":0.9,\"weightSearch\":\"\"}";
static const char *const NEW_CONFIG =
    "{\"activeDecks\":[1],\"addToCur\":true,\"collapseTime\":1200,\"curDeck\":1,\"dayLearnFirst\":false,"
    "\"dueCounts\":true,\"estTimes\":true,\"newSpread\":0,\"sched2021\":true,\"schedVer\":2,\"sortBackwards\":false,"
    "\"sortType\":\"noteFld\",\"timeLim\":0}";

// --- Small helpers ---

int64_t syncNumber(const json_t *obj, const char *key, int64_t fallback)
{
    const json_t *v = json_object_get(obj, key);
    if (json_is_integer(v))
        return json_integer_value(v);
    if (json_is_real(v) && fabs(json_real_value(v)) < 9e15)
        return (int64_t)json_real_value(v);
    if (json_is_boolean(v))
        return json_is_true(v);
    if (json_is_string(v) && json_string_value(v)[0])  // Old collections keep some ids as text.
        return strtoll(json_string_value(v), NULL, 10);
    return fallback;
}

const char *syncText(const json_t *obj, const char *key)
{
    const char *s = json_string_value(json_object_get(obj, key));
    return s ? s : "";
}

static float decimal(const json_t *obj, const char *key, float fallback)
{
    const json_t *v = json_object_get(obj, key);
    float f = json_is_number(v) ? (float)json_number_value(v) : fallback;
    return isfinite(f) ? f : fallback;
}

static int clampInt(int64_t v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

// A float as JSON with the digits it was meant to have: 0.9, not 0.89999997615814209.
static json_t *realJson(float v)
{
    char text[32];
    snprintf(text, sizeof(text), "%.5g", (double)v);
    return json_real(strtod(text, NULL));
}

static json_t *floatsJson(const float *v, int count)
{
    json_t *a = json_array();
    for (int i = 0; i < count; i++)
        json_array_append_new(a, realJson(v[i]));
    return a;
}

static void setInt(json_t *obj, const char *key, int64_t v)
{
    json_object_set_new(obj, key, json_integer(v));
}

static void setText(json_t *obj, const char *key, const char *text)
{
    json_object_set_new(obj, key, json_string(text));
}

static json_t *parse(const char *text)
{
    return json_loads(text, 0, NULL);
}

// The server's JSON of a record, or Anki's for a new one.
static json_t *baseJson(Collection *col, const char *kind, int64_t id, const char *fresh)
{
    json_t *j = syncRawGet(col, kind, id);
    if (json_is_object(j))
        return j;
    json_decref(j);
    return parse(fresh);
}

int syncMinutesWest(int64_t unix_secs)
{
    time_t t = (time_t)unix_secs;
    struct tm local;
    if (!localtime_r(&t, &local))
        return 0;
    int64_t as_utc = dayFromCivil(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400 +
                     local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
    return (int)((unix_secs - as_utc) / 60);
}

int64_t syncFirstDay(const json_t *config, int64_t crt, int rollover)
{
    const json_t *west = json_object_get(config, "creationOffset");
    if (!json_is_number(west))
        return dayNumber(crt + 3600, rollover);  // An old collection: its creation is at the day's start.
    int64_t local = crt - clampInt((int64_t)json_number_value(west), -23 * 60, 23 * 60) * 60;
    return local >= 0 ? local / 86400 : -((-local + 86399) / 86400);
}

int64_t syncDueIn(int type, int64_t due, int64_t first_day)
{
    return type == CARD_NEW || due >= DUE_IS_TIME ? due : due + first_day;
}

int64_t syncDueOut(int type, int64_t due, int64_t first_day)
{
    return type == CARD_NEW || due >= DUE_IS_TIME ? due : due - first_day;
}

// --- Note types ---

static json_t *fieldsJson(const Notetype *nt)
{
    json_t *a = json_array();
    for (int i = 0; i < nt->field_count; i++) {
        json_t *f = parse(NEW_FIELD);
        setText(f, "name", nt->fields[i]);
        setInt(f, "ord", i);
        json_array_append_new(a, f);
    }
    return a;
}

static json_t *templatesJson(const Notetype *nt)
{
    json_t *a = json_array();
    for (int i = 0; i < nt->template_count; i++) {
        json_t *t = parse(NEW_TEMPLATE);
        setText(t, "name", nt->templates[i].name);
        setInt(t, "ord", i);
        setText(t, "qfmt", nt->templates[i].qfmt);
        setText(t, "afmt", nt->templates[i].afmt);
        json_array_append_new(a, t);
    }
    return a;
}

json_t *syncNotetypeJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    json_t *j = syncRawGet(col, SYNC_NOTETYPE, id);
    if (!json_is_object(j)) {  // KaiCards doesn't change note types: only one the server never saw is written anew.
        json_decref(j);
        Notetype nt;
        if (!colNotetypeGet(col, id, &nt))
            return NULL;
        j = parse(NEW_NOTETYPE);
        setInt(j, "id", id);
        setText(j, "name", nt.name);
        setInt(j, "type", nt.kind);
        setInt(j, "sortf", nt.sort_idx);
        setText(j, "css", nt.css);
        json_object_set_new(j, "flds", fieldsJson(&nt));
        json_object_set_new(j, "tmpls", templatesJson(&nt));
        notetypeFree(&nt);
    }
    setInt(j, "mod", stamp->now);
    setInt(j, "usn", stamp->usn);
    return j;
}

// --- Decks ---

// One of the deck's "[day, amount]" pairs: today's amount, or none if it was of another day.
static void setToday(json_t *deck, const char *key, int64_t day, const int *amount)
{
    json_t *pair = json_object_get(deck, key);
    int64_t kept = json_integer_value(json_array_get(pair, 0)) == day ? json_integer_value(json_array_get(pair, 1)) : 0;
    json_object_set_new(deck, key, json_pack("[I,I]", (json_int_t)day, (json_int_t)(amount ? *amount : kept)));
}

json_t *syncDeckJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    Deck d;
    if (!colDeckGet(col, id, &d))
        return NULL;
    json_t *j = baseJson(col, SYNC_DECK, id, NEW_DECK);
    char known[DECK_NAME_MAX];
    snprintf(known, sizeof(known), "%s", syncText(j, "name"));  // Cut as it was kept here.
    if (strcmp(known, d.name) != 0)
        setText(j, "name", d.name);
    setInt(j, "id", id);
    setInt(j, "conf", d.preset);
    json_object_set_new(j, "collapsed", json_boolean(d.collapsed));
    int64_t day = stamp->today - stamp->first_day;
    if (day >= 0) {
        int new_done = 0, rev_done = 0;
        sqlite3_stmt *st = colPrepare(col, "SELECT new_done, rev_done FROM daily WHERE did = ? AND day = ?");
        if (st) {
            sqlite3_bind_int64(st, 1, id);
            sqlite3_bind_int64(st, 2, stamp->today);
            if (sqlite3_step(st) == SQLITE_ROW) {
                new_done = sqlite3_column_int(st, 0);
                rev_done = sqlite3_column_int(st, 1);
            }
            sqlite3_finalize(st);
        }
        setToday(j, "newToday", day, &new_done);
        setToday(j, "revToday", day, &rev_done);
        setToday(j, "lrnToday", day, NULL);
        setToday(j, "timeToday", day, NULL);
    }
    setInt(j, "mod", stamp->now);
    setInt(j, "usn", stamp->usn);
    return j;
}

// --- Presets ---

static void readSteps(const json_t *list, float *steps, int *count)
{
    if (!json_is_array(list))
        return;
    *count = 0;
    for (size_t i = 0; i < json_array_size(list) && *count < STEPS_MAX; i++) {
        double v = json_number_value(json_array_get(list, i));
        if (v > 0 && v < 1e7)
            steps[(*count)++] = (float)v;
    }
}

static void readWeights(const json_t *json, Preset *p)
{
    static const char *const KEYS[] = {"fsrsParams6", "fsrsParams5", "fsrsWeights"};
    for (int k = 0; k < 3; k++) {
        const json_t *list = json_object_get(json, KEYS[k]);
        size_t n = json_array_size(list);
        if (n == 0 || n > FSRS_PARAMS)
            continue;
        for (size_t i = 0; i < n; i++) {
            float w = (float)json_number_value(json_array_get(list, i));
            p->weights[i] = isfinite(w) ? w : 0.0f;
        }
        p->weight_count = (int)n;
        return;
    }
}

void syncPresetFromJson(const json_t *json, Preset *p)
{
    presetDefaults(p);
    p->id = syncNumber(json, "id", 1);
    snprintf(p->name, sizeof(p->name), "%s", syncText(json, "name"));
    const json_t *fresh = json_object_get(json, "new"), *rev = json_object_get(json, "rev"),
                 *lapse = json_object_get(json, "lapse");
    p->new_per_day = clampInt(syncNumber(fresh, "perDay", 20), 0, 9999);
    p->reviews_per_day = clampInt(syncNumber(rev, "perDay", 200), 0, 99999);
    readSteps(json_object_get(fresh, "delays"), p->learn_steps, &p->learn_count);
    readSteps(json_object_get(lapse, "delays"), p->relearn_steps, &p->relearn_count);
    const json_t *ints = json_object_get(fresh, "ints");
    if (json_array_size(ints) >= 2) {
        p->graduating_ivl = clampInt(json_integer_value(json_array_get(ints, 0)), 1, 36500);
        p->easy_ivl = clampInt(json_integer_value(json_array_get(ints, 1)), 1, 36500);
    }
    p->starting_ease = (float)clampInt(syncNumber(fresh, "initialFactor", 2500), 1300, 10000) / 1000.0f;
    p->new_random = syncNumber(fresh, "order", 1) == 0;
    p->bury_new = syncNumber(fresh, "bury", 0) != 0;
    p->easy_bonus = decimal(rev, "ease4", 1.3f);
    p->interval_modifier = decimal(rev, "ivlFct", 1.0f);
    p->maximum_ivl = clampInt(syncNumber(rev, "maxIvl", 36500), 1, 36500);
    p->hard_multiplier = decimal(rev, "hardFactor", 1.2f);
    p->bury_reviews = syncNumber(rev, "bury", 0) != 0;
    p->lapse_multiplier = decimal(lapse, "mult", 0.0f);
    p->minimum_lapse_ivl = clampInt(syncNumber(lapse, "minInt", 1), 1, 36500);
    p->leech_threshold = clampInt(syncNumber(lapse, "leechFails", 8), 0, 9999);
    p->leech_suspend = syncNumber(lapse, "leechAction", 1) == 0;
    p->desired_retention = decimal(json, "desiredRetention", 0.9f);
    if (!(p->desired_retention >= 0.1f && p->desired_retention <= 0.99f))
        p->desired_retention = 0.9f;
    readWeights(json, p);
}

static bool sameSteps(const float *a, int na, const float *b, int nb)
{
    if (na != nb)
        return false;
    for (int i = 0; i < na; i++)
        if (fabsf(a[i] - b[i]) > SAME)
            return false;
    return true;
}

static void patchInt(json_t *obj, const char *key, int was, int is)
{
    if (was != is)
        setInt(obj, key, is);
}

static void patchReal(json_t *obj, const char *key, float was, float is)
{
    if (fabsf(was - is) > SAME)
        json_object_set_new(obj, key, realJson(is));
}

static void patchBool(json_t *obj, const char *key, bool was, bool is)
{
    if (was != is)
        json_object_set_new(obj, key, json_boolean(is));
}

// What changed in a preset (from was to p) written over its JSON.
static void patchPreset(json_t *j, const Preset *was, const Preset *p)
{
    json_t *fresh = json_object_get(j, "new"), *rev = json_object_get(j, "rev"), *lapse = json_object_get(j, "lapse");
    if (strcmp(was->name, p->name) != 0)
        setText(j, "name", p->name);
    patchInt(fresh, "perDay", was->new_per_day, p->new_per_day);
    patchInt(rev, "perDay", was->reviews_per_day, p->reviews_per_day);
    if (!sameSteps(was->learn_steps, was->learn_count, p->learn_steps, p->learn_count))
        json_object_set_new(fresh, "delays", floatsJson(p->learn_steps, p->learn_count));
    if (!sameSteps(was->relearn_steps, was->relearn_count, p->relearn_steps, p->relearn_count))
        json_object_set_new(lapse, "delays", floatsJson(p->relearn_steps, p->relearn_count));
    if (was->graduating_ivl != p->graduating_ivl || was->easy_ivl != p->easy_ivl)
        json_object_set_new(fresh, "ints", json_pack("[i,i,i]", p->graduating_ivl, p->easy_ivl, 0));
    patchInt(fresh, "initialFactor", (int)lroundf(was->starting_ease * 1000), (int)lroundf(p->starting_ease * 1000));
    if (was->new_random != p->new_random)
        setInt(fresh, "order", p->new_random ? 0 : 1);
    patchBool(fresh, "bury", was->bury_new, p->bury_new);
    patchReal(rev, "ease4", was->easy_bonus, p->easy_bonus);
    patchReal(rev, "ivlFct", was->interval_modifier, p->interval_modifier);
    patchInt(rev, "maxIvl", was->maximum_ivl, p->maximum_ivl);
    patchReal(rev, "hardFactor", was->hard_multiplier, p->hard_multiplier);
    patchBool(rev, "bury", was->bury_reviews, p->bury_reviews);
    patchReal(lapse, "mult", was->lapse_multiplier, p->lapse_multiplier);
    patchInt(lapse, "minInt", was->minimum_lapse_ivl, p->minimum_lapse_ivl);
    patchInt(lapse, "leechFails", was->leech_threshold, p->leech_threshold);
    if (was->leech_suspend != p->leech_suspend)
        setInt(lapse, "leechAction", p->leech_suspend ? 0 : 1);
    patchReal(j, "desiredRetention", was->desired_retention, p->desired_retention);
    if (p->weight_count && !sameSteps(was->weights, was->weight_count, p->weights, p->weight_count))
        json_object_set_new(j, p->weight_count == 21 ? "fsrsParams6" : p->weight_count == 19 ? "fsrsParams5" : "fsrsWeights",
                            floatsJson(p->weights, p->weight_count));
}

json_t *syncPresetJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    Preset p, was;
    if (!colPresetGet(col, id, &p))
        return NULL;
    json_t *j = baseJson(col, SYNC_PRESET, id, NEW_PRESET);
    static const char *const PARTS[] = {"new", "rev", "lapse"};
    json_t *fresh = parse(NEW_PRESET);
    for (int i = 0; i < 3; i++)
        if (!json_is_object(json_object_get(j, PARTS[i])))
            json_object_set(j, PARTS[i], json_object_get(fresh, PARTS[i]));
    json_decref(fresh);
    syncPresetFromJson(j, &was);
    patchPreset(j, &was, &p);
    setInt(j, "id", id);
    setInt(j, "mod", stamp->now);
    setInt(j, "usn", stamp->usn);
    return j;
}

// --- Notes, cards and reviews ---

json_t *syncNoteJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT guid, mid, mod, tags, flds FROM notes WHERE id = ?");
    if (!st)
        return NULL;
    sqlite3_bind_int64(st, 1, id);
    json_t *j = NULL;
    if (sqlite3_step(st) == SQLITE_ROW) {
        int64_t mod = sqlite3_column_int64(st, 2), dirty = 0;
        syncDirty(col, SYNC_NOTE, id, &dirty);
        j = json_pack("[I,s,I,I,i,s,s,s,s,i,s]", (json_int_t)id, (const char *)sqlite3_column_text(st, 0),
                      (json_int_t)sqlite3_column_int64(st, 1), (json_int_t)(dirty > mod ? dirty : mod), stamp->usn,
                      (const char *)sqlite3_column_text(st, 3), (const char *)sqlite3_column_text(st, 4), "", "", 0, "");
    }
    sqlite3_finalize(st);
    return j;
}

// A card's "data": what the server's had, with FSRS's state as it is now.
static char *cardData(Collection *col, const Card *c)
{
    json_t *d = syncRawGet(col, SYNC_CARD, c->id);
    if (!json_is_object(d)) {
        json_decref(d);
        d = json_object();
    }
    if (c->has_memory) {
        json_object_set_new(d, "s", realJson(c->stability));
        json_object_set_new(d, "d", realJson(c->difficulty));
        Deck deck;
        Preset p;
        float w[FSRS_PARAMS];
        if (colDeckGet(col, c->did, &deck) && colPresetGet(col, deck.preset, &p) && p.fsrs &&
            fsrsParameters(p.weights, p.weight_count, w)) {
            json_object_set_new(d, "dr", realJson(p.desired_retention));
            json_object_set_new(d, "decay", realJson(w[FSRS_PARAMS - 1]));
        }
    } else {
        json_object_del(d, "s");
        json_object_del(d, "d");
    }
    if (c->type == CARD_NEW) {
        json_object_del(d, "lrt");
    } else {
        int64_t last = syncQueryInt(col, "SELECT max(id) FROM revlog WHERE cid = ? AND ease > 0", c->id, 0) / 1000;
        if (last > syncNumber(d, "lrt", 0))
            setInt(d, "lrt", last);
    }
    char *text = json_object_size(d) ? json_dumps(d, JSON_COMPACT) : strdup("");
    json_decref(d);
    return text;
}

json_t *syncCardJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    Card c;
    if (!colCardGet(col, id, &c))
        return NULL;
    int64_t dirty = 0;
    syncDirty(col, SYNC_CARD, id, &dirty);
    char *data = cardData(col, &c);
    json_t *j = data ? json_array() : NULL;
    // In its own deck, out of any filtered one (odue and odid 0): as a card is after it's answered.
    const int64_t before[] = {c.id, c.nid, c.did, c.ord, dirty > c.mod ? dirty : c.mod, stamp->usn, c.type, c.queue,
                              syncDueOut(c.type, c.due, stamp->first_day), c.ivl < 0 ? 0 : c.ivl,
                              clampInt(c.factor, 0, 65535), c.reps, c.lapses, c.left, 0, 0, c.flags & 7};
    for (size_t i = 0; j && i < sizeof(before) / sizeof(before[0]); i++)
        json_array_append_new(j, json_integer(before[i]));
    if (j)
        json_array_append_new(j, json_string(data));
    free(data);
    return j;
}

json_t *syncRevlogJson(Collection *col, int64_t id, const SyncStamp *stamp)
{
    sqlite3_stmt *st = colPrepare(col, "SELECT cid, ease, ivl, last_ivl, factor, time, type FROM revlog WHERE id = ?");
    if (!st)
        return NULL;
    sqlite3_bind_int64(st, 1, id);
    json_t *j = NULL;
    if (sqlite3_step(st) == SQLITE_ROW)
        j = json_pack("[I,I,i,i,i,i,i,i,i]", (json_int_t)id, (json_int_t)sqlite3_column_int64(st, 0), stamp->usn,
                      clampInt(sqlite3_column_int64(st, 1), 0, 255), sqlite3_column_int(st, 2),
                      sqlite3_column_int(st, 3), clampInt(sqlite3_column_int64(st, 4), 0, 1 << 30),
                      clampInt(sqlite3_column_int64(st, 5), 0, 1 << 30), sqlite3_column_int(st, 6));
    sqlite3_finalize(st);
    return j;
}

json_t *syncConfigJson(Collection *col, int64_t crt, const SyncStamp *stamp)
{
    json_t *j = baseJson(col, SYNC_CONFIG, 0, NEW_CONFIG);
    setInt(j, "creationOffset", syncMinutesWest(crt));
    setInt(j, "localOffset", syncMinutesWest(stamp->now));
    setInt(j, "rollover", col->rollover);
    setInt(j, "nextPos", colNextNewPosition(col));
    bool fsrs = syncQueryInt(col, "SELECT max(fsrs) FROM presets", 0, 1) != 0;
    json_object_set_new(j, "fsrs", json_boolean(fsrs));
    return j;
}
