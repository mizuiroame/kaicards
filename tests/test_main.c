#include <stdio.h>
#include <stdlib.h>

#include "check.h"

int g_failures;
int g_checks;

int main(void)
{
    setenv("TZ", "UTC", 1);
    testDaytime();
    testFsrs();
    testSteps();
    testSched();
    testTemplate();
    testCompat();
    testCompatSelectors();
    testProto();
    testCollection();
    testStudy();
    testImport();
    testCardview();
    testSha1();
    testSyncAddress();
    testSyncZip();
    testSyncPrefs();
    testSyncStore();
    testFileIo();
    testUpdate();
    testStats();
    testWebp();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
