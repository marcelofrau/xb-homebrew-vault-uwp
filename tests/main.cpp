#include "pch.h"
#include "TestRunner.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    const std::string filter = argc > 1 ? argv[1] : "";
    int passed = 0;
    int failed = 0;
    int skipped = 0;

    for (const auto& tc : xbv::test::Registry()) {
        const std::string full = tc.suite + "." + tc.name;
        if (!filter.empty() && full.find(filter) == std::string::npos) {
            ++skipped;
            continue;
        }
        try {
            tc.fn();
            ++passed;
        } catch (const std::exception& e) {
            ++failed;
            fprintf(stderr, "[FAIL] %s\n       %s\n", full.c_str(), e.what());
        } catch (...) {
            ++failed;
            fprintf(stderr, "[FAIL] %s\n       unknown exception\n", full.c_str());
        }
    }

    printf("XBVaultTests: %d passed, %d failed", passed, failed);
    if (skipped > 0) printf(" (%d filtered)", skipped);
    printf("\n");
    return failed == 0 ? 0 : 1;
}
