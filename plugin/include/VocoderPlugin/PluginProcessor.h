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

class VocoderPluginAudioProcessor
    : public juce::AudioProcessor,
      public juce::AudioProcessorValueTreeState::Listener {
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
  void parameterChanged(const juce::String &parameterID,
                        float newValue) override;
  //==============================================================================
  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  // TODO undo manager
  juce::AudioProcessorValueTreeState parameters;

private:
  // fftSize, overlap and therefore the plugin latency are declared static
  static constexpr auto fftOrder = 10;
  static constexpr auto fftSize = 1 << fftOrder;
  static constexpr int overlap = 2;
  static constexpr int hopSize = fftSize / overlap;

  //==============================================================================
  // plugin state
  
  // store parameter values that will be updated just once every processBlock
  // call to avoid unnecessary loading from treestate
  juce::SmoothedValue<float> smoothedVocoderGain;
  juce::SmoothedValue<float> smoothedDryVoiceGain;
  juce::SmoothedValue<float> smoothedDryCarrierGain;
  float tone;

  //Test with a normalization
  float max_voice_value = 1;

  // TODO If the sample rate is 88.2 or 96 khz
  // bool highSampleRate = false;

  bool isStereo = true;

  // buffers for fft calculations
  juce::dsp::FFT fft;
  std::array<float, fftSize> inputBufferVoice;
  std::array<float, 2 * fftSize> fftDataVoice;
  std::array<std::array<float, fftSize>, 2> inputBufferCarrier;
  std::array<std::array<float, 2 * fftSize>, 2> fftDataCarrier;
  std::array<std::array<float, fftSize>, 2> outputBuffer;

  int inputBufferIndex = 0;
  int outputBufferIndex = 0;
  int numSamplesWrittenToOutput = 0;
  int numOutputBufferSamplesReady = 0;
  int hopCounter = 0;

  juce::dsp::WindowingFunction<float> window;

  std::vector<int> bandBounds;
  std::vector<float> bandGains;

  // custom functions
  std::vector<int> getLogSpace(int lowerBound, int UpperBound, int num);
  void calculateBandBounds();
  void pushNextSampleIntoBuffer(int sampleIndex,
                                juce::AudioBuffer<float> &voiceInput,
                                juce::AudioBuffer<float> &carrierInput);
  void convertToMono(juce::AudioBuffer<float> &buffer);
  void calculateBandGains();
  void applyGain(int channel);
  void monoOrStereo();

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VocoderPluginAudioProcessor)
};
