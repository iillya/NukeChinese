#include "../qt_compatibility.h"

int wmain(int argc, wchar_t** argv) {
    using NukeQtCompatibility::supportedRuntime;
    // A Qt 5.15.2 build must not be admitted to older Qt 5.15 patch levels,
    // Qt 5.12, or Qt 6; an equal or newer Qt 5 patch is a valid candidate.
    const bool runtimeFloor = supportedRuntime("5.15.2", 5, 15, 2) &&
           supportedRuntime("5.15.3", 5, 15, 2) &&
           supportedRuntime("5.16.0", 5, 15, 2) &&
           !supportedRuntime("5.15.1", 5, 15, 2) &&
           !supportedRuntime("5.12.5", 5, 15, 2) &&
           !supportedRuntime("6.5.3", 5, 15, 2) &&
           supportedRuntime("6.5.3", 6, 5, 3) &&
           !supportedRuntime("6.5.2", 6, 5, 3);
    if (!runtimeFloor || argc != 3) return 1;
    return NukeQtCompatibility::completeFamily(argv[2], 5, 15, 2) &&
           NukeQtCompatibility::missingQtImport(argv[1], argv[2], 5).empty() &&
           !NukeQtCompatibility::missingQtImport(argv[1], argv[2], 6).empty()
        ? 0 : 2;
}
