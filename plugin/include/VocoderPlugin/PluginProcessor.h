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

private:
  static constexpr auto fftOrder = 10;
  static constexpr auto fftSize = 1 << fftOrder;
  static constexpr int overlap = 2;
  static constexpr int hopSize = fftSize / overlap;

  //==============================================================================
  // plugin state
  // TODO undo manager
  // TODO initialize?
  juce::AudioProcessorValueTreeState parameters;
  float paramDryVoiceGain;
  float paramDryCarrierGain;
  float paramVocoderGain;

  // If the sample rate is 88.2 or 96 khz
  // bool highSampleRate = false;
  // TODO depending on fftorder

  bool isStereo = true;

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
  // std::array<int, 2> fifoIndexVoice = {0, 0};
  // std::array<int, 2> fifoIndexCarrier = {0, 0};
  // std::array<int, 2> hopCounterVoice = {0, 0};
  // std::array<int, 2> hopCounterCarrier = {0, 0};
  // std::array<bool, 2> nextFFTBlockReadyVoice = {false, false};
  // std::array<bool, 2> nextFFTBlockReadyCarrier = {false, false};
  juce::dsp::WindowingFunction<float> window;

  std::vector<int> bandBounds;
  std::vector<float> bandGains;

  std::vector<int> getLogSpace(int lowerBound, int UpperBound, int num);
  void calculateBandBounds();
  void pushNextSampleIntoFifo(int sampleIndex,
                              juce::dsp::AudioBlock<float> &block,
                              juce::AudioBuffer<float> &output);
  void convertToMono(juce::AudioBuffer<float> &buffer);
  void calculateBandGains();
  void applyGain(int channel);
  void monoOrStereo();

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VocoderPluginAudioProcessor)
};
