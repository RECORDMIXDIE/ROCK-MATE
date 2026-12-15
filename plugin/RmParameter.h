// ROCK-MATE plugin shell — the host-visible parameter.
//
// The host's normalised value (a float, 0..1) is the stored truth; range, steps, value text and typed entry come from the
// engine's parameter table through ParamSpec, the same functions the panel uses, so host automation, the host's own
// controls and the panel agree. Discrete parameters snap to their steps. Reads are lock-free atomics, safe on any thread.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "ParamSpec.h"
#include <atomic>

namespace rm {

class RmParameter final : public juce::AudioProcessorParameterWithID
{
public:
    explicit RmParameter(int paramId)
        : juce::AudioProcessorParameterWithID(juce::ParameterID { shell::key(paramId), 1 },
                                                juce::String::fromUTF8(shell::hostName(paramId))),
          id(paramId),
          discrete(shell::isDiscrete(paramId)),
          steps(shell::numSteps(paramId)),
          defaultNormalised(static_cast<float>(shell::defaultNorm(paramId))),
          normalised(defaultNormalised)
    {
    }

    int paramId() const noexcept { return id; }
    float norm() const noexcept { return normalised.load(std::memory_order_relaxed); }
    double plain() const noexcept { return shell::normToPlain(id, double(norm())); }
    int index() const noexcept { return shell::stepIndex(id, plain()); }
    bool on() const noexcept { return norm() >= 0.5f; }

    // audio thread (MIDI rhythm select, START/STOP note): store without telling the host now; the processor's timer
    // tells it on the message thread (RockMateProcessor::notifyHostOfAudioThreadChanges)
    void setFromAudioThread(float n) noexcept { normalised.store(shell::snapNorm(id, n), std::memory_order_relaxed); }

    juce::String textFor(float n) const
    {
        return juce::String::fromUTF8(shell::plainText(id, shell::normToPlain(id, double(shell::snapNorm(id, n)))).c_str());
    }

    float getValue() const override { return norm(); }
    void setValue(float newValue) override { normalised.store(shell::snapNorm(id, newValue), std::memory_order_relaxed); }
    float getDefaultValue() const override { return defaultNormalised; }
    int getNumSteps() const override { return discrete ? steps : juce::AudioProcessorParameter::getNumSteps(); }
    bool isDiscrete() const override { return discrete; }
    bool isBoolean() const override { return shell::isBoolean(id); }
    bool isAutomatable() const override { return true; }
    juce::String getText(float v, int) const override { return textFor(v); }
    juce::String getLabel() const override { return {}; }

    juce::StringArray getAllValueStrings() const override
    {
        juce::StringArray out;
        if (! discrete) return out;
        for (int i = 0; i < steps; ++i) out.add(textFor(static_cast<float>(double(i) / double(steps - 1))));
        return out;
    }

    float getValueForText(const juce::String& text) const override
    {
        double p = 0.0;
        if (shell::parseText(id, text.toStdString(), p)) return static_cast<float>(shell::plainToNorm(id, p));
        return norm();
    }

private:
    const int id;
    const bool discrete;
    const int steps;
    const float defaultNormalised;
    std::atomic<float> normalised;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RmParameter)
};

} // namespace rm
