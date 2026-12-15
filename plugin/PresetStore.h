// ROCK-MATE plugin shell — USER preset files and the per-user settings file (adapted from the RECORDMIXDIE JIVA shell).
// File access only; ordering and navigation live in PresetModel. Message thread only, never the audio thread.
#pragma once
#include <juce_core/juce_core.h>
#include "PresetModel.h"

namespace rm {

class PresetStore
{
public:
    PresetStore();

    // macOS ~/Library/Application Support/RECORDMIXDIE/ROCK-MATE/Presets; Linux ~/.config/RECORDMIXDIE/ROCK-MATE/Presets
    static juce::File defaultDirectory();
    static void setDefaultDirectoryForTests(const juce::File& dir);   // tests never touch the user's own presets
    static juce::File userDirectory();
    void setDirectory(const juce::File& dir) { directory = dir; }
    juce::File getDirectory() const { return directory; }

    std::vector<std::string> names() const;           // A-Z
    bool exists(const std::string& name) const;
    bool load(const std::string& name, shell::PresetValues& out) const;
    // Writes, reads back and compares. False with `reason` (uppercase, panel-ready) if what is on disk is not what was asked.
    bool save(const std::string& name, const shell::PresetValues& values, juce::String& reason) const;
    bool remove(const std::string& name) const;

    int loadUiScale() const;                          // 0 if none
    void saveUiScale(int percent) const;

    static constexpr const char* fileExtension = ".rockmatepreset";

private:
    struct Entry { std::string name; juce::File file; };
    std::vector<Entry> scan() const;
    juce::File settingsFile() const { return directory.getSiblingFile("Settings.txt"); }
    juce::File directory;
};

bool samePresetValues(const shell::PresetValues& a, const shell::PresetValues& b);

} // namespace rm
