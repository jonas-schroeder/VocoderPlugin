#pragma once

#include "PluginProcessor.h"

//==============================================================================
class VocoderPluginAudioProcessorEditor : public juce::AudioProcessorEditor {
public:
  VocoderPluginAudioProcessorEditor(VocoderPluginAudioProcessor &);
  ~VocoderPluginAudioProcessorEditor() override;

  //==============================================================================
  void paint(juce::Graphics &) override;
  void resized() override;

private:
  // This reference is provided as a quick way for your editor to
  // access the processor object that created it.
  VocoderPluginAudioProcessor &audioProcessor;

  // gui controls
  juce::Slider numChan;
  juce::Slider midiVolume;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(
      VocoderPluginAudioProcessorEditor)
};
