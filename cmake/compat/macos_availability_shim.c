/* Cross-build only (see CMakeLists.txt): runtime support for @available / __builtin_available.
 *
 * Apple's Clang takes these two functions from its compiler runtime library
 * (libclang_rt.osx.a), which a Linux Clang installation does not have. They answer
 * "is the running macOS at least version X?". JUCE uses such checks to decide
 * whether newer AppKit calls may be made, so a wrong answer could call something the
 * running system lacks. This implementation reads the real system version once from
 * the kernel ("kern.osproductversion", present on every macOS this plugin supports:
 * 11.0 and later). If the version cannot be read it reports 0.0.0, so every check
 * answers "no" and the older code path is taken.
 *
 * A native Mac build never compiles this file.
 */
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <dispatch/dispatch.h>

static int32_t icOsMajor = 0, icOsMinor = 0, icOsPatch = 0;
static dispatch_once_t icOsOnce;

static void icReadOsVersion (void* unused)
{
    char text[64];
    size_t length = sizeof (text) - 1;
    char* p = text;
    (void) unused;

    if (sysctlbyname ("kern.osproductversion", text, &length, NULL, 0) != 0 || length == 0)
        return;

    text[length < sizeof (text) ? length : sizeof (text) - 1] = '\0';
    icOsMajor = (int32_t) strtol (p, &p, 10);
    if (*p == '.') { ++p; icOsMinor = (int32_t) strtol (p, &p, 10); }
    if (*p == '.') { ++p; icOsPatch = (int32_t) strtol (p, &p, 10); }
}

__attribute__ ((visibility ("hidden")))
int32_t __isOSVersionAtLeast (int32_t major, int32_t minor, int32_t patch)
{
    dispatch_once_f (&icOsOnce, NULL, icReadOsVersion);

    if (icOsMajor != major) return icOsMajor > major;
    if (icOsMinor != minor) return icOsMinor > minor;
    return icOsPatch >= patch;
}

__attribute__ ((visibility ("hidden")))
int32_t __isPlatformVersionAtLeast (uint32_t platform, uint32_t major, uint32_t minor, uint32_t patch)
{
    (void) platform; /* this file is only ever built for macOS */
    return __isOSVersionAtLeast ((int32_t) major, (int32_t) minor, (int32_t) patch);
}
