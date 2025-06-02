/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

//==============================================================================
/**
 */
class VocoderPluginAudioProcessor : public juce::AudioProcessor {
public:
  //==============================================================================
  VocoderPluginAudioProcessor();
  ~VocoderPluginAudioProcessor() override;

  //==============================================================================
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;

#ifndef JucePlugin_PreferredChannelConfigurations
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
#endif

  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

  //==============================================================================
  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override;

  //==============================================================================
  const juce::String getName() const override;

  bool acceptsMidi() const override;
  bool producesMidi() const override;
  bool isMidiEffect() const override;
  double getTailLengthSeconds() const override;

  //==============================================================================
  int getNumPrograms() override;
  int getCurrentProgram() override;
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  void changeProgramName(int index, const juce::String &newName) override;

  //==============================================================================
  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

private:
  //==============================================================================
  // plugin state
  // TODO undo manager
  // TODO initialize?
  juce::AudioProcessorValueTreeState parameters;

  bool isVoiceInputChannelStereo;
  bool isCarrierInputChannelStereo;
  bool isOutputChannelStereo;

  bool forceVoiceInputMono = true;
  bool forceCarrierInputMono = false;
  bool forceOutputMono = false;

  // If the sample rate is 88.2 or 96 khz
  bool highSampleRate = false;
  u_int fftOrder;
  u_int fftSize;
  // TODO depending on fftorder

  juce::dsp::FFT forwardFFT;
  juce::dsp::FFT inverseFFT;

  std::vector<int> getLogSpace(int lowerBound, int UpperBound, int num);
  std::vector<int> getBandBounds(int lowerBound, int UpperBound, int num);

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VocoderPluginAudioProcessor)
};
