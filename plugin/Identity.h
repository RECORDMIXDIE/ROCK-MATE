// ROCK-MATE — release identity shared by the shell, its tests and the release scripts (master BR01; docs/RELEASE.md).
// The CMake target is RockMate; everything a host, a user or the installer shows uses kProductName exactly.
#pragma once

namespace rm {
constexpr const char* kProductName      = "ROCK-MATE";                  // host-visible name, bundle "ROCK-MATE.vst3"
constexpr const char* kVendorName       = "RECORDMIXDIE";               // vendor / company (uppercase, single word)
constexpr const char* kBundleId         = "com.recordmixdie.rockmate";
constexpr const char* kVst3Category     = "Instrument|Drum";            // hosts list it as a drum instrument
constexpr const char* kManufacturerCode = "Rmdx";                       // shared by the RECORDMIXDIE catalogue (JIVA)
constexpr const char* kPluginCode       = "Rkmt";                       // this product's own; never change (VST3 class ID)
} // namespace rm
