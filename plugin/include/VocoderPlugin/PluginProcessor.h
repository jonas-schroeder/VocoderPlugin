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
struct NumChannelsToProcess {
  int voiceInput = 1;
  int carrierInput = 2;
  int output = 2;
};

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
  static constexpr auto fftOrder = 10;
  static constexpr auto fftSize = 1 << fftOrder;

  //==============================================================================
  // plugin state
  // TODO undo manager
  // TODO initialize?
  juce::AudioProcessorValueTreeState parameters;

  // bool isVoiceInputChannelStereo;
  // bool isCarrierInputChannelStereo;
  // bool isOutputChannelStereo;

  NumChannelsToProcess numChannelsToProcess;

  // If the sample rate is 88.2 or 96 khz
  // bool highSampleRate = false;
  // TODO depending on fftorder

  juce::dsp::FFT fft;
  std::array<std::array<float, fftSize>, 2> fifoVoice;
  std::array<std::array<float, fftSize * 2>, 2> fftDataVoice;
  std::array<std::array<float, fftSize>, 2> fifoCarrier;
  std::array<std::array<float, fftSize * 2>, 2> fftDataCarrier;
  std::array<int, 2> fifoIndex = {0, 0};
  std::array<bool, 2> nextFFTBlockReady = {false, false};

  std::vector<int> bandBounds;

  std::vector<int> getLogSpace(int lowerBound, int UpperBound, int num);
  void calculateBandBounds();
  void pushNextSampleIntoFifo(float sample, int channel);
  void convertToMono(juce::AudioBuffer<float> &buffer);
  void calculateNumChannelsToProcess();
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VocoderPluginAudioProcessor)
};
