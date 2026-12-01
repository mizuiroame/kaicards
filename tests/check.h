// A minimal check macro shared by the host test files.
#pragma once

#include <stdio.h>

extern int g_failures;
extern int g_checks;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        g_checks++;                                                                  \
        if (!(cond)) {                                                               \
            g_failures++;                                                            \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                            \
    } while (0)

#define TMP_ROOT "/tmp/kaicards_test"
#define FIXTURES "fixtures"  // Made by make_fixtures.py, relative to tests/build.

void testDaytime(void);
void testFsrs(void);
void testSteps(void);
void testSched(void);
void testTemplate(void);
void testProto(void);
void testCollection(void);
void testStudy(void);
void testImport(void);
void testCompat(void);
void testCompatSelectors(void);
void testCardview(void);
void testSha1(void);
void testSyncAddress(void);
void testSyncZip(void);
void testSyncPrefs(void);
void testSyncStore(void);
void testFileIo(void);
void testUpdate(void);
void testStats(void);
void testWebp(void);
