/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
// TODO linear gain change smoothed

//==============================================================================
VocoderPluginAudioProcessor::VocoderPluginAudioProcessor()
    : AudioProcessor(
          BusesProperties()
              .withInput("InputVoice", juce::AudioChannelSet::stereo(), true)
              .withInput("InputCarrier", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, juce::Identifier("Parameters"), // TODO undo?
                 {

                     std::make_unique<juce::AudioParameterInt>(
                         "numBands",        // parameterID
                         "Number of bands", // parameter name
                         0,                 // minimum value
                         64,  // maximum value TODO adaptive max value
                         32), // default value
                     std::make_unique<juce::AudioParameterBool>(
                         "enableTemporalSmoothing",   // parameterID
                         "Enable temporal smoothing", // parameter name
                         false),
                     std::make_unique<juce::AudioParameterFloat>(
                         "temporalSmoothingAmount",   // parameterID
                         "Temporal Smoothing Amount", // parameter name
                         0.0f,                        // minimum value
                         1.0f,                        // maximum value
                         0.0f),                       // default value,
                     std::make_unique<juce::AudioParameterBool>(
                         "enableSpectralSmoothing",   // parameterID
                         "Enable spectral smoothing", // parameter name
                         false),
                     std::make_unique<juce::AudioParameterInt>(
                         "spectralSmoothingAmount",   // parameterID
                         "Spectral Smoothing Amount", // parameter name
                         0,                           // minimum value
                         20,                          // maximum value
                         0),                          // default value,
                     std::make_unique<juce::AudioParameterBool>(
                         "enableCompression",            // parameterID
                         "Enable band gain compression", // parameter name
                         false),
                     std::make_unique<juce::AudioParameterChoice>(
                         "compType",        // parameterID
                         "Compressor type", // parameter name
                         juce::StringArray{"soft-clip limiter",
                                           "compression"}, // choices
                         0                                 // default index
                         ),
                     std::make_unique<juce::AudioParameterFloat>(
                         "compThreshold",         // parameterID
                         "Compression threshold", // parameter name
                         0.0f,                    // minimum value
                         50.0f,                   // maximum value
                         20.0f),                  // default value
                     std::make_unique<juce::AudioParameterFloat>(
                         "makeUpGain",        // parameterID
                         "Make-up Gain (dB)", // parameter name
                         -20.0f,              // minimum value
                         20.0f,               // maximum value
                         0.0f),               // default value
                     std::make_unique<juce::AudioParameterFloat>(
                         "tone",         // parameterID
                         "Vocoder tone", // parameter name
                         -1.0f,          // minimum value (darker)
                         1.0f,           // maximum value (brighter)
                         0.0f),          // default value (neutral)
                     std::make_unique<juce::AudioParameterFloat>(
                         "k",   // parameterID
                         "k",   // parameter name
                         0.0f,  // minimum value (darker)
                         5.0f,  // maximum value (brighter)
                         1.0f), // default value (neutral)

                     std::make_unique<juce::AudioParameterFloat>(
                         "vocoderGain",    // parameterID
                         "Vocoder volume", // parameter name
                         0.0f,             // minimum value
                         10.0f,            // maximum value
                         1.0f),            // default value
                     std::make_unique<juce::AudioParameterFloat>(
                         "dryVoiceGain",     // parameterID
                         "Dry voice volume", // parameter name
                         0.0f,               // minimum value
                         2.0f,               // maximum value
                         0.0f),              // default value
                     std::make_unique<juce::AudioParameterFloat>(
                         "dryCarrierGain",     // parameterID
                         "Dry carrier volume", // parameter name
                         0.0f,                 // minimum value
                         2.0f,                 // maximum value
                         0.0f),                // default value
                     std::make_unique<juce::AudioParameterBool>(
                         "forceMono", // parameterID
                         "ForceMono", // parameter name
                         false)       //
                 }),
      fft(fftOrder), window(fftSize, juce::dsp::WindowingFunction<float>::hann)

{
  parameters.addParameterListener("forceMono", this);
  parameters.addParameterListener("numBands", this);
  //  parameters.addParameterListener("gainShapingType", this);
}

VocoderPluginAudioProcessor::~VocoderPluginAudioProcessor() {
  parameters.removeParameterListener("forceMono", this);
  parameters.removeParameterListener("numBands", this);
}

//==============================================================================
const juce::String VocoderPluginAudioProcessor::getName() const {
  return JucePlugin_Name;
}

bool VocoderPluginAudioProcessor::acceptsMidi() const {
#if JucePlugin_WantsMidiInput
  return true;
#else
  return false;
#endif
}

bool VocoderPluginAudioProcessor::producesMidi() const {
#if JucePlugin_ProducesMidiOutput
  return true;
#else
  return false;
#endif
}

bool VocoderPluginAudioProcessor::isMidiEffect() const {
#if JucePlugin_IsMidiEffect
  return true;
#else
  return false;
#endif
}

double VocoderPluginAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int VocoderPluginAudioProcessor::getNumPrograms() {
  return 1; // NB: some hosts don't cope very well if you tell them there are 0
            // programs, so this should be at least 1, even if you're not really
            // implementing programs.
}

int VocoderPluginAudioProcessor::getCurrentProgram() { return 0; }

void VocoderPluginAudioProcessor::setCurrentProgram(int index) {}

const juce::String VocoderPluginAudioProcessor::getProgramName(int index) {
  return {};
}

void VocoderPluginAudioProcessor::changeProgramName(
    int index, const juce::String &newName) {}

void VocoderPluginAudioProcessor::parameterChanged(
    const juce::String &parameterID, float newValue) {
  if (parameterID == "numBands") {
    calculateBandBounds();
  } else if (parameterID == "forceMono") {
    monoOrStereo();
  }
}
//==============================================================================
void VocoderPluginAudioProcessor::prepareToPlay(double sampleRate,
                                                int samplesPerBlock) {
  // Use this method as the place to do any pre-playback
  // initialisation that you need..

  // todo update on change of parameters
  setLatencySamples(hopSize);

  monoOrStereo();
  calculateBandBounds();

  // set gain smoothing to 10ms depending on sampleRate
  smoothedVocoderGain.reset(sampleRate, 0.01);
  smoothedDryVoiceGain.reset(sampleRate, 0.01);
  smoothedDryCarrierGain.reset(sampleRate, 0.01);

  // clear buffers
  std::fill(inputBufferVoice.begin(), inputBufferVoice.end(), 0.0f);
  std::fill(fftDataVoice.begin(), fftDataVoice.end(), 0.0f);
  for (int i = 0; i < 2; ++i) {
    std::fill(inputBufferCarrier[i].begin(), inputBufferCarrier[i].end(), 0.0f);
    std::fill(fftDataCarrier[i].begin(), fftDataCarrier[i].end(), 0.0f);
    std::fill(outputBuffer[i].begin(), outputBuffer[i].end(), 0.0f);
  }
}

void VocoderPluginAudioProcessor::releaseResources() {
  // When playback stops, you can use this as an opportunity to free up any
  // spare memory, etc.
}

// TODO check if its working
#ifndef JucePlugin_PreferredChannelConfigurations
bool VocoderPluginAudioProcessor::isBusesLayoutSupported(
    const BusesLayout &layouts) const {
  // This is the place where you check if the layout is supported.
  // In this template code we only support mono or stereo.
  // Some plugin hosts, such as certain GarageBand versions, will only
  // load plugins that support stereo bus layouts.
  auto voiceInputSet = layouts.getChannelSet(true, 0);
  bool voiceStereoOrMono = voiceInputSet == juce::AudioChannelSet::mono() ||
                           voiceInputSet == juce::AudioChannelSet::stereo();

  auto carrierInputSet = layouts.getChannelSet(true, 1);
  bool carrierStereoOrMono = carrierInputSet == juce::AudioChannelSet::stereo();

  auto outputSet = layouts.getChannelSet(false, 0);
  bool outputStereoOrMono = outputSet == juce::AudioChannelSet::mono() ||
                            outputSet == juce::AudioChannelSet::stereo();

  return voiceStereoOrMono && carrierStereoOrMono && outputStereoOrMono;
}
#endif

void VocoderPluginAudioProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                               juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;
  auto numSamples = buffer.getNumSamples();

  // Get parameter values
  smoothedVocoderGain.setTargetValue(
      parameters.getRawParameterValue("vocoderGain")->load() / 10.0f);
  smoothedDryVoiceGain.setTargetValue(
      parameters.getRawParameterValue("dryVoiceGain")->load());
  smoothedDryCarrierGain.setTargetValue(
      parameters.getRawParameterValue("dryCarrierGain")->load());
  // dryVoiceGain = parameters.getRawParameterValue("dryVoiceGain")->load();
  // dryCarrierGain = parameters.getRawParameterValue("dryCarrierGain")->load();
  //// do not know why it is too loud but scale vocoder volume to a reasonable
  //// amount
  // vocoderGain = parameters.getRawParameterValue("vocoderGain")->load()
  // / 10.f;
  tone = parameters.getRawParameterValue("tone")->load();

  juce::dsp::AudioBlock<float> block(buffer);

  // Split input buffers
  auto voiceInput = getBusBuffer(buffer, true, 0);   // Voice input bus
  auto carrierInput = getBusBuffer(buffer, true, 1); // Carrier input bus
  auto output = getBusBuffer(buffer, false, 0);      // Output bus
  // Optionally convert to mono
  if (voiceInput.getNumChannels() > 1) {
    convertToMono(voiceInput);
  }
  if (!isStereo) {
    convertToMono(carrierInput);
  }
  numSamplesWrittenToOutput = 0;
  for (int sampleIndex = 0; sampleIndex < numSamples; ++sampleIndex) {
    // TODO why pass block and not the busses?
    pushNextSampleIntoFifo(sampleIndex, block, output);
    while (numOutputBufferSamplesReady > 0 &&
           numSamplesWrittenToOutput < numSamples) {
      int idx =
          (outputBufferIndex - numOutputBufferSamplesReady + fftSize) % fftSize;

      output.setSample(0, numSamplesWrittenToOutput, outputBuffer[0][idx]);
      outputBuffer[0][idx] = 0.0f; // Clear after reading
      if (isStereo) {
        output.setSample(1, numSamplesWrittenToOutput, outputBuffer[1][idx]);
        outputBuffer[1][idx] = 0.0f;
      }
      // outputBufferIndex = (outputBufferIndex + 1) % fftSize;
      ++numSamplesWrittenToOutput;
      --numOutputBufferSamplesReady;
    }
  }
}

//==============================================================================
bool VocoderPluginAudioProcessor::hasEditor() const {
  return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor *VocoderPluginAudioProcessor::createEditor() {
  return new VocoderPluginAudioProcessorEditor(*this);
}

//==============================================================================
void VocoderPluginAudioProcessor::getStateInformation(
    juce::MemoryBlock &destData) {
  // You should use this method to store your parameters in the memory block.
  // You could do that either as raw data, or use the XML or ValueTree classes
  // as intermediaries to make it easy to save and load complex data.
  juce::MemoryOutputStream mos(destData, true);
  parameters.state.writeToStream(mos);
}

void VocoderPluginAudioProcessor::setStateInformation(const void *data,
                                                      int sizeInBytes) {
  // You should use this method to restore your parameters from this memory
  // block, whose contents will have been created by the getStateInformation()
  // call.
  auto tree = juce::ValueTree::readFromData(data, sizeInBytes);
  if (tree.isValid()) {
    parameters.replaceState(tree);
  } // TODO eventually do more to restore
}

void VocoderPluginAudioProcessor::pushNextSampleIntoFifo(
    int sampleIndex, juce::dsp::AudioBlock<float> &block,
    juce::AudioBuffer<float> &output) {
  // push samples to voice buffer
  inputBufferVoice[inputBufferIndex] = block.getSample(0, sampleIndex);

  // push samples to carrier buffer
  // TODO use input busses instead 0of completet block
  inputBufferCarrier[0][inputBufferIndex] = block.getSample(2, sampleIndex);
  if (isStereo) {
    inputBufferCarrier[1][inputBufferIndex] = block.getSample(3, sampleIndex);
  }

  inputBufferIndex = (inputBufferIndex + 1) % fftSize;
  hopCounter++;
  if (hopCounter >= hopSize) {
    // copy samples from ring buffers to the beginning of fftData arrays
    for (int i = 0; i < fftSize; ++i) {
      int idx = (inputBufferIndex + i) % fftSize;
      fftDataVoice[i] = inputBufferVoice[idx];
      fftDataCarrier[0][i] = inputBufferCarrier[0][idx];
      if (isStereo) {
        fftDataCarrier[1][i] = inputBufferCarrier[1][idx];
      }
    }
    window.multiplyWithWindowingTable(fftDataVoice.data(), fftSize);
    // check if its 1024 + 1 samples
    fft.performFrequencyOnlyForwardTransform(fftDataVoice.data(), true);
    calculateBandGains();
    //     TODO smooth spectrum?
    window.multiplyWithWindowingTable(fftDataCarrier[0].data(), fftSize);
    fft.performRealOnlyForwardTransform(fftDataCarrier[0].data(), true);
    applyGain(0);
    if (isStereo) {
      window.multiplyWithWindowingTable(fftDataCarrier[1].data(), fftSize);
      fft.performRealOnlyForwardTransform(fftDataCarrier[1].data(), true);
      applyGain(1);
    }

    // inverse FFT
    fft.performRealOnlyInverseTransform(fftDataCarrier[0].data());
    // window.multiplyWithWindowingTable(fftDataCarrier[0].data(), fftSize);
    if (isStereo) {
      fft.performRealOnlyInverseTransform(fftDataCarrier[1].data());
      // window.multiplyWithWindowingTable(fftDataCarrier[1].data(), fftSize);
    }
    for (int i = 0; i < fftSize; ++i) {
      // Output buffer is a ring buffer, add with overlap
      // int outIdx = (inputBufferIndex + i - hopSize + fftSize) % fftSize;
      if (numOutputBufferSamplesReady != 0) {
        DBG("ERROR not all outputbuffer samples used\n");
      }
      int idx = (inputBufferIndex + i) % fftSize;

      float vocoderGain = smoothedVocoderGain.getNextValue();
      float dryVoiceGain = smoothedDryVoiceGain.getNextValue();
      float dryCarrierGain = smoothedDryCarrierGain.getNextValue();

      if (i < hopSize) {
        outputBuffer[0][outputBufferIndex] +=
            vocoderGain * fftDataCarrier[0][i];
      } else {
        outputBuffer[0][outputBufferIndex] =
            vocoderGain * fftDataCarrier[0][i] +
            dryVoiceGain * inputBufferVoice[idx] +
            dryCarrierGain * inputBufferCarrier[0][idx];
        ;
      }
      // TODO load dry voice gain just in case of changed parameter.. make a
      // variable for that
      if (isStereo) {
        if (i < hopSize) {
          outputBuffer[1][outputBufferIndex] +=
              vocoderGain * fftDataCarrier[1][i];
        } else {
          outputBuffer[1][outputBufferIndex] =
              vocoderGain * fftDataCarrier[1][i] +
              dryVoiceGain * inputBufferVoice[idx] +
              dryCarrierGain * inputBufferCarrier[1][idx];
          ;
        }
      }
      outputBufferIndex = (outputBufferIndex + 1) % fftSize;
    }
    outputBufferIndex = (outputBufferIndex - hopSize + fftSize) % fftSize;
    numOutputBufferSamplesReady = hopSize;
    hopCounter = 0;
    // dryInputBuffer = {inputBufferVoice, inputBufferCarrier[0],
    //                   inputBufferCarrier[1]};
  }
}

std::vector<int> VocoderPluginAudioProcessor::getLogSpace(int lowerBound,
                                                          int UpperBound,
                                                          int num) {
  std::vector<int> result;
  result.reserve(num);
  double step = 0;
  if (lowerBound > 0 && UpperBound > 0) {
    step = (log10(UpperBound) - log10(lowerBound)) / num;
  }
  double exponent = 0;
  result.push_back(lowerBound);
  auto lastVal = lowerBound;
  int newVal = 0;
  for (int i = 0; i < num; ++i) {
    exponent = log10(lowerBound) + (i + 1) * step;
    newVal = round(pow(10, exponent));
    if (newVal != lastVal) {
      result.push_back(newVal);
      std::cout << "new regular value" << newVal << "\n";
    } else {
      newVal++;
      std::cout << "new  value after duplicate" << newVal << "\n";
      // result.push_back(newVal);
      if (newVal < UpperBound) {
        auto subRange = getLogSpace(newVal, UpperBound, num - i - 1);
        result.insert(result.end(), subRange.begin(), subRange.end());
      }
      return result;
    }
    lastVal = newVal;
  }
  return result;
}

void VocoderPluginAudioProcessor::calculateBandBounds() {
  // TODO check if works correctly with this weir dpushbak 0 and then
  // decrement??
  bandBounds.clear();
  auto logSpace = getLogSpace(
      1, fftSize / 2 + 1, parameters.getRawParameterValue("numBands")->load());
  // decrement because in logSpace there is no zero value
  for (auto x : logSpace) {
    x--;
    bandBounds.push_back(x);
  }
}

void VocoderPluginAudioProcessor::convertToMono(
    juce::AudioBuffer<float> &buffer) {
  auto leftChannel = buffer.getReadPointer(0);
  auto rightChannel = buffer.getReadPointer(1);
  auto monoOutput = buffer.getWritePointer(0); // Write mono to left channel
  const int numSamples = buffer.getNumSamples();
  for (int sample = 0; sample < numSamples; ++sample) {
    monoOutput[sample] = 0.5f * (leftChannel[sample] + rightChannel[sample]);
  }
}

// TODO check if it uses also the last freq bin
void VocoderPluginAudioProcessor::calculateBandGains() {
  // Initialize on first run or when numBands changed
  if (bandGains.size() != bandBounds.size() - 1) {
    bandGains.resize(bandBounds.size() - 1);
    std::fill(bandGains.begin(), bandGains.end(), 0.0f);
  }

  // load the current spectral smoothign parameters
  bool spectralSmoothingEnabled =
      parameters.getRawParameterValue("enableSpectralSmoothing")->load();
  int spectralSmoothingAmount =
      spectralSmoothingEnabled
          ? parameters.getRawParameterValue("spectralSmoothingAmount")->load()
          : 0;

  // load the current temporal smoothing parameters
  bool temporalSmoothingEnabled =
      parameters.getRawParameterValue("enableTemporalSmoothing")->load();
  float temporalSmoothingAmount =
      temporalSmoothingEnabled
          ? parameters.getRawParameterValue("temporalSmoothingAmount")->load() *
                0.5f
          : 0.0f;

  // load the current compEnabled parameter and if enabled the other comp
  // parameters
  bool compEnabled =
      parameters.getRawParameterValue("enableCompression")->load();
  float threshold = 0;
  float makeupGain = 0;
  int compType = 0;

  if (compEnabled) {
    // load threshold in db and convert to linear
    // threshold = std::pow(
    //    10.0f,
    //    parameters.getRawParameterValue("compThreshold")->load() / 20.0f);
    threshold = parameters.getRawParameterValue("compThreshold")->load();
    // load makeUp Gain in db and convert to linear
    makeupGain = std::pow(
        10.0f, parameters.getRawParameterValue("makeUpGain")->load() / 20.0f);
    // load compression type, 0 stands for soft-clipping limiter, 1 for
    // compression
    compType = parameters.getRawParameterValue("compType")->load();
  }
  // if (spectralSmoothingEnabled) {
  //   // Simple moving average over all bins
  //   std::vector<float> smoothedFft(fftDataVoice.size(), 0.0f);
  //   int window = spectralSmoothingAmount * 2 + 1;
  //   for (int i = 0; i < fftDataVoice.size(); ++i) {
  //     int start = std::max(0, i - spectralSmoothingAmount);
  //     int end =
  //         std::min((int)fftDataVoice.size(), i + spectralSmoothingAmount +
  //         1);
  //     float sum = 0.0f;
  //     for (int j = start; j < end; ++j) {
  //       sum += fftDataVoice[j];
  //     }
  //     smoothedFft[i] = sum / (end - start);
  //   }
  //   std::copy(smoothedFft.begin(), smoothedFft.end(), fftDataVoice.begin());
  // }

  for (int i = 0; i < bandBounds.size() - 1; ++i) {
    // calculate mean of each band, fft bins are always >=0
    float mean =
        std::accumulate(fftDataVoice.begin() + bandBounds[i],
                        fftDataVoice.begin() + bandBounds[i + 1], 0.0f) /
        (bandBounds[i + 1] - bandBounds[i]);

    // apply exponential moving average (EMA) for temporal smoothing if enabled
    float gain = temporalSmoothingEnabled
                     ? temporalSmoothingAmount * bandGains[i] +
                           (1.0f - temporalSmoothingAmount) * mean
                     : mean;

    // if enabled apply soft-clipping limiter (0) or compression (1) for samples
    // over threshold and apply makeup gain, store the new band gains
    if (compEnabled) {
      // amount that the gain is over the threshold
      float over = gain - threshold;
      if (compType == 0 && gain > threshold) {
        bandGains[i] = (threshold + std::tanh(over)) * makeupGain;
      } else if (compType == 1 && gain > threshold) {
        float k = parameters.getRawParameterValue("k")
                      ->load(); // adjust for desired softness
        bandGains[i] =
            (threshold + (1.0f - std::exp(-k * over)) / k) * makeupGain;
      } else {
        bandGains[i] = gain * makeupGain;
      }
    } else {
      bandGains[i] = gain;
    }
  }

  // load the current tone parameter
  int numBands = bandGains.size();

  // apply tone to the already logarithmic spaced bands for musical effect
  for (int i = 0; i < numBands; ++i) {
    // tilt: -1 = dark, 0 = flat, +1 = bright
    float tilt = 1.0f;
    if (numBands > 1)
      tilt = tone * (2.0f * i / (numBands - 1) - 1.0f) + 1.0f;
    bandGains[i] *= tilt;
  }
}
void VocoderPluginAudioProcessor::applyGain(int channel) {
  for (int i = 0; i < bandBounds.size() - 1; ++i) {
    // loop over fftDataCarrier of one band and apply gain to every sample
    for (int freqBin = bandBounds[i]; freqBin < bandBounds[i + 1]; ++freqBin) {
      fftDataCarrier[channel][2 * freqBin] *= bandGains[i];     // real part
      fftDataCarrier[channel][2 * freqBin + 1] *= bandGains[i]; // imag part
    }
  }
}

void VocoderPluginAudioProcessor::monoOrStereo() {
  auto layout = getBusesLayout();
  isStereo =
      !(layout.getChannelSet(false, 0) == juce::AudioChannelSet::mono() ||
        layout.getChannelSet(true, 1) == juce::AudioChannelSet::mono() ||
        parameters.getRawParameterValue("forceMono")->load());
}
//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new VocoderPluginAudioProcessor();
}
