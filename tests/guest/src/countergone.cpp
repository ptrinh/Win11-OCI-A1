// A program takes a performance counter out of its query and goes on with the others, as Chrome does.
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <stdio.h>

int main() {
    PDH_HQUERY query;
    PDH_HCOUNTER c[3];
    const wchar_t* names[] = {L"\\Processor Information(_Total)\\% Processor Time", L"\\Processor Information(0,0)\\% Idle Time",
                              L"\\Processor Information(0,_Total)\\% User Time"};
    printf("open: %lx\n", PdhOpenQueryW(nullptr, 0, &query));
    for (int i = 0; i < 3; ++i) printf("add: %lx\n", PdhAddEnglishCounterW(query, names[i], 0, &c[i]));
    // One that goes before anything was collected has no place among the query's data yet.
    PDH_HCOUNTER early;
    printf("add and remove: %lx", PdhAddEnglishCounterW(query, L"\\Processor Information(0,1)\\% Idle Time", 0, &early));
    printf(" %lx\n", PdhRemoveCounter(early));
    fflush(stdout);
    printf("collect: %lx\n", PdhCollectQueryData(query));
    for (int gone = 0; gone < 2; ++gone) {
        printf("remove: %lx\n", PdhRemoveCounter(c[gone]));
        for (int i = 0; i < 20; ++i) {
            const PDH_STATUS s = PdhCollectQueryData(query);
            if (s) printf("collect: %lx\n", s);
            Sleep(10);
        }
        PDH_FMT_COUNTERVALUE v{};
        const PDH_STATUS s = PdhGetFormattedCounterValue(c[2], PDH_FMT_DOUBLE, nullptr, &v);
        printf("the last one: %lx, %s\n", s, v.doubleValue >= 0 && v.doubleValue <= 100 ? "0 to 100" : "something else");
    }
    // Added again, in the place of those that went.
    printf("add: %lx\n", PdhAddEnglishCounterW(query, names[0], 0, &c[0]));
    for (int i = 0; i < 3; ++i) printf("collect: %lx\n", PdhCollectQueryData(query)), Sleep(20);
    printf("close: %lx\n", PdhCloseQuery(query));
}
