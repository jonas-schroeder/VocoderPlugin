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

  //// gui controls
  //juce::slider numchan;
  //juce::slider midivolume;

  struct SliderWithLabel
  {
      juce::Slider slider;
      juce::Label label;
      std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
  };

  std::vector<std::unique_ptr<SliderWithLabel>> sliders;

  // Helper to create sliders
  void addSlider(const juce::String& paramID, const juce::String& labelText, int x, int linearWidth, int linearHeight);


  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(
      VocoderPluginAudioProcessorEditor)
};
