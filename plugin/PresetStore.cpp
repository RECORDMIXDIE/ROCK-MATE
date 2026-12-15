// ROCK-MATE plugin shell — user preset files and the per-user settings file. See PresetStore.h.
#include "PresetStore.h"
#include "Identity.h"

namespace rm {

using namespace shell;

PresetStore::PresetStore() : directory(defaultDirectory()) {}

bool samePresetValues(const PresetValues& a, const PresetValues& b)
{
    if (! a.paramsEqual(b) || a.hasPatterns != b.hasPatterns || a.hasSeed != b.hasSeed) return false;
    if (a.hasSeed && a.seed != b.seed) return false;
    if (a.hasPatterns)
        for (int r = 0; r < kNumRhythms; ++r)
            if (! samePattern(a.patterns[size_t(r)], b.patterns[size_t(r)])) return false;
    return true;
}

namespace {
juce::File& directoryForTests() { static juce::File dir; return dir; }
} // namespace

void PresetStore::setDefaultDirectoryForTests(const juce::File& dir) { directoryForTests() = dir; }

juce::File PresetStore::userDirectory()
{
    auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile("Application Support");
   #endif
    return base.getChildFile(kVendorName).getChildFile(kProductName).getChildFile("Presets");
}

juce::File PresetStore::defaultDirectory()
{
    return directoryForTests() != juce::File() ? directoryForTests() : userDirectory();
}

std::vector<PresetStore::Entry> PresetStore::scan() const
{
    std::vector<Entry> entries;
    if (! directory.isDirectory()) return entries;
    auto files = directory.findChildFiles(juce::File::findFiles, false, juce::String("*") + fileExtension);
    files.sort();
    for (const auto& f : files) {
        std::string name;
        PresetValues values;
        if (! decodePreset(f.loadFileAsString().toStdString(), name, values)) continue;
        name = trimName(name);
        if (name.empty()) name = f.getFileNameWithoutExtension().toStdString();
        bool duplicate = false;
        for (const auto& e : entries) if (e.name == name) duplicate = true;
        if (! duplicate) entries.push_back({ name, f });
    }
    return entries;
}

std::vector<std::string> PresetStore::names() const
{
    std::vector<std::string> out;
    for (const auto& e : scan()) out.push_back(e.name);
    return sortUserNames(out);
}

bool PresetStore::exists(const std::string& rawName) const
{
    const std::string name = trimName(rawName);
    for (const auto& e : scan()) if (e.name == name) return true;
    return false;
}

bool PresetStore::load(const std::string& name, PresetValues& out) const
{
    for (const auto& e : scan()) {
        if (e.name != name) continue;
        std::string stored;
        return decodePreset(e.file.loadFileAsString().toStdString(), stored, out);
    }
    return false;
}

bool PresetStore::save(const std::string& rawName, const PresetValues& values, juce::String& reason) const
{
    const std::string name = trimName(rawName);
    if (name.empty()) { reason = "NOT SAVED: EMPTY NAME"; return false; }

    if (! directory.isDirectory() && directory.createDirectory().failed()) {
        reason = "NOT SAVED: NO FOLDER";
        return false;
    }

    // overwrite the file that already holds this name, otherwise pick an unused file name
    juce::File target;
    for (const auto& e : scan()) if (e.name == name) target = e.file;
    if (target == juce::File()) {
        const juce::String stem = juce::String::fromUTF8(presetFileStem(name).c_str());
        target = directory.getChildFile(stem + fileExtension);
        for (int n = 2; target.exists() && n < 1000; ++n)
            target = directory.getChildFile(stem + " (" + juce::String(n) + ")" + fileExtension);
    }

    const std::string text = encodePreset(name, values);
    if (! target.replaceWithText(juce::String::fromUTF8(text.c_str()), false, false, "\n")) {
        reason = "NOT SAVED: WRITE FAILED";
        return false;
    }

    // read back what is actually on disk
    std::string storedName;
    PresetValues storedValues;
    if (! decodePreset(target.loadFileAsString().toStdString(), storedName, storedValues) || storedName != name || ! samePresetValues(storedValues, values)) {
        reason = "NOT SAVED: READ-BACK";
        return false;
    }
    return true;
}

bool PresetStore::remove(const std::string& name) const
{
    bool removed = false;
    for (const auto& e : scan())
        if (e.name == name) removed = e.file.deleteFile() || removed;
    return removed;
}

int PresetStore::loadUiScale() const
{
    KeyValues kv;
    int version = 0;
    const auto file = settingsFile();
    if (! file.existsAsFile() || ! decodeKeyValues(file.loadFileAsString().toStdString(), "ROCKMATESETTINGS", version, kv)) return 0;
    return juce::String(kv.get("ui.scale")).getIntValue();
}

void PresetStore::saveUiScale(int percent) const
{
    const auto file = settingsFile();
    if (! file.getParentDirectory().isDirectory() && file.getParentDirectory().createDirectory().failed()) return;
    KeyValues kv;
    kv.set("ui.scale", std::to_string(percent));
    file.replaceWithText(juce::String(encodeKeyValues("ROCKMATESETTINGS", 1, kv)), false, false, "\n");
}

} // namespace rm
