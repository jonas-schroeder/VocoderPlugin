/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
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
                         64,                // maximum value
                         32),               // default value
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
      // use hann window, works nice with 50% overlap
      fft(fftOrder), window(fftSize, juce::dsp::WindowingFunction<float>::hann)

{
  // add listeners to just updated bandBounds and isStereo when parameters
  // change
  parameters.addParameterListener("forceMono", this);
  parameters.addParameterListener("numBands", this);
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
  // latency of the plugin is determined by the hopSize, report it to host
  setLatencySamples(hopSize);

  // initially check if the plugin should process in mono otr stereo
  monoOrStereo();
  // initially calculate the bandBounds
  calculateBandBounds();

  // set gain smoothing to 10ms depending on sampleRate
  smoothedVocoderGain.reset(sampleRate, 0.01);
  smoothedDryVoiceGain.reset(sampleRate, 0.01);
  smoothedDryCarrierGain.reset(sampleRate, 0.01);

  // initialize buffers with 0.0f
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

// TODO check how its working, how it would be possible to have mono carrier and
// comment it correctly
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

  // Get gain parameter values every processBlock
  // do not know why it is too loud but scale vocoder volume by 1/10 to a
  // reasonable amount
  smoothedVocoderGain.setTargetValue(
      parameters.getRawParameterValue("vocoderGain")->load() / 10.0f);
  smoothedDryVoiceGain.setTargetValue(
      parameters.getRawParameterValue("dryVoiceGain")->load());
  smoothedDryCarrierGain.setTargetValue(
      parameters.getRawParameterValue("dryCarrierGain")->load());
  tone = parameters.getRawParameterValue("tone")->load();

  juce::dsp::AudioBlock<float> block(buffer);

  // Split input buffers
  auto voiceInput = getBusBuffer(buffer, true, 0);   // Voice input bus
  auto carrierInput = getBusBuffer(buffer, true, 1); // Carrier input bus
  auto output = getBusBuffer(buffer, false, 0);      // Output bus
  // Optionally convert to mono
  // if (voiceInput.getNumChannels() > 1) {
  //  convertToMono(voiceInput);
  //}

  if (!isStereo) {
    convertToMono(carrierInput);
  }
  numSamplesWrittenToOutput = 0;
  for (int sampleIndex = 0; sampleIndex < numSamples; ++sampleIndex) {
    pushNextSampleIntoBuffer(sampleIndex, voiceInput, carrierInput);
    while (numOutputBufferSamplesReady > 0 &&
           numSamplesWrittenToOutput < numSamples) {
      int idx =
          (outputBufferIndex - numOutputBufferSamplesReady + fftSize) % fftSize;
      if (idx < 0) {
        DBG("uppsi");
      }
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

void VocoderPluginAudioProcessor::pushNextSampleIntoBuffer(
    int sampleIndex, juce::AudioBuffer<float> &voiceInput,
    juce::AudioBuffer<float> &carrierInput) {
  // push samples to input buffers
  inputBufferVoice[inputBufferIndex] = voiceInput.getSample(0, sampleIndex);
  if (std::isnan(inputBufferVoice[inputBufferIndex])) {
    DBG("nan");
  }
  inputBufferCarrier[0][inputBufferIndex] =
      carrierInput.getSample(0, sampleIndex);
  if (isStereo) {
    inputBufferCarrier[1][inputBufferIndex] =
        carrierInput.getSample(1, sampleIndex);
  }

  // update buffer in a circular way
  inputBufferIndex = (inputBufferIndex + 1) % fftSize;
  // increment hopCounter to track when to calculate fft, gains and ifft next
  // time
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

    // apply window and the perform FFTs
    window.multiplyWithWindowingTable(fftDataVoice.data(), fftSize);
    // just get the magnitude values, because no phase info is needed to
    // calculate band gains
    fft.performFrequencyOnlyForwardTransform(fftDataVoice.data(), true);
    calculateBandGains();
    window.multiplyWithWindowingTable(fftDataCarrier[0].data(), fftSize);
    // get magnitude and phase info for carrier, because it has to be
    // transformed back
    fft.performRealOnlyForwardTransform(fftDataCarrier[0].data(), true);
    applyGain(0);
    if (isStereo) {
      window.multiplyWithWindowingTable(fftDataCarrier[1].data(), fftSize);
      fft.performRealOnlyForwardTransform(fftDataCarrier[1].data(), true);
      applyGain(1);
    }

    // inverse FFT
    fft.performRealOnlyInverseTransform(fftDataCarrier[0].data());
    if (isStereo) {
      fft.performRealOnlyInverseTransform(fftDataCarrier[1].data());
    }
    for (int i = 0; i < fftSize; ++i) {
      // Output buffer is a ring buffer, add with overlap
      if (numOutputBufferSamplesReady != 0) {
        DBG("ERROR not all outputbuffer samples used\n");
      }
      int idx = (inputBufferIndex + i) % fftSize;

      // get the smoothed gain values
      float vocoderGain = smoothedVocoderGain.getNextValue();
      float dryVoiceGain = smoothedDryVoiceGain.getNextValue();
      float dryCarrierGain = smoothedDryCarrierGain.getNextValue();

      // add the windowed and vocoded signal in the overlap with applied vocoder
      // gain
      if (i < hopSize) {
        outputBuffer[0][outputBufferIndex] +=
            vocoderGain * fftDataCarrier[0][i];
        // not yet overlapping part, jsut write the windowed and vocoded signal
        // here, only write the dry signals with applied gains here, because the
        // are continous and must not be overlapped
      } else {
        outputBuffer[0][outputBufferIndex] =
            vocoderGain * fftDataCarrier[0][i] +
            dryVoiceGain * inputBufferVoice[idx] +
            dryCarrierGain * inputBufferCarrier[0][idx];
        ;
      }
      // if stereo processing is enabled do the same to the second channel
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
      // update index in a ring buffer way
      outputBufferIndex = (outputBufferIndex + 1) % fftSize;
    }
    // ,add fftSize to prevent negative values, fftSize is always greater or
    // equal than hopsize
    // TODO check if this update could be done to often and cofuse the writing
    // to audio driver output, maybe use two different buffers?
    outputBufferIndex = (outputBufferIndex - hopSize + fftSize) % fftSize;
    numOutputBufferSamplesReady = hopSize;
    hopCounter = 0;
  }
}

// recursive function to calculate num roughly logarithmical spaced indices
// without duplicates between and including two borders
std::vector<int> VocoderPluginAudioProcessor::getLogSpace(int lowerBound,
                                                          int UpperBound,
                                                          int num) {
  std::vector<int> result;
  double step = 0;
  double exponent = 0;
  int newVal = 0;

  // prevent log10(0)
  if (lowerBound > 0 && UpperBound > 0) {
    step = (log10(UpperBound) - log10(lowerBound)) / num;
  }
  // first bound is always lowerBound
  result.push_back(lowerBound);
  // store lastVal to check for duplicates
  auto lastVal = lowerBound;
  for (int i = 0; i < num; ++i) {
    // calculate new value
    exponent = log10(lowerBound) + (i + 1) * step;
    // rounding to integer value can produce duplicates
    newVal = round(pow(10, exponent));
    // add if no duplicate
    if (newVal != lastVal) {
      result.push_back(newVal);
    } else {
      // if duplicate increment by one
      newVal++;
      // if there are still more values needed, call the function recursevely
      // with the new value as lowerBound and with the remaining num
      if (newVal < UpperBound) {
        auto subRange = getLogSpace(newVal, UpperBound, num - i - 1);
        // finally put concatenate the vectors of the recursive function calls
        result.insert(result.end(), subRange.begin(), subRange.end());
      }
      return result;
    }
    lastVal = newVal;
  }
  return result;
}

void VocoderPluginAudioProcessor::calculateBandBounds() {
  bandBounds.clear();
  // call the function starting with 1 to prevent log10(0)
  auto logSpace = getLogSpace(
      1, fftSize / 2 + 1, parameters.getRawParameterValue("numBands")->load());
  // decrement because in logSpace there is no zero value to get actual indices
  // stasrting from 0
  for (auto x : logSpace) {
    x--;
    bandBounds.push_back(x);
  }
}

void VocoderPluginAudioProcessor::convertToMono(
    juce::AudioBuffer<float> &buffer) {
  auto leftChannel = buffer.getReadPointer(0);
  auto rightChannel = buffer.getReadPointer(1);
  auto monoOutput =
      buffer.getWritePointer(0); // Write mono signal to left channel
  const int numSamples = buffer.getNumSamples();
  for (int sample = 0; sample < numSamples; ++sample) {
    // mulitply by 0.5 to compensate for louder signal
    monoOutput[sample] = 0.5f * (leftChannel[sample] + rightChannel[sample]);
  }
}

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
  float makeupGain = parameters.getRawParameterValue("makeUpGain")->load()/1000;

  if (compEnabled) {
    threshold = parameters.getRawParameterValue("compThreshold")->load();
    // load makeUp Gain in db and convert to linear
    makeupGain = std::pow(
        10.0f, parameters.getRawParameterValue("makeUpGain")->load() / 20.0f);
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
        (bandBounds[i + 1] - bandBounds[i]+1)/24.0; // Normalization factor of 24.0
    max_voice_value = std::max(max_voice_value, mean);

    // apply exponential moving average (EMA) for temporal smoothing if enabled
    float gain = temporalSmoothingEnabled
                     ? temporalSmoothingAmount * bandGains[i] +
                           (1.0f - temporalSmoothingAmount) * mean
                     : mean;

    // if enabled apply compression for samples
    // over threshold and apply makeup gain, store the new band gains
    if (compEnabled) {
      if (gain > threshold) {
        // amount that the gain is over the threshold
        float over = gain - threshold;
        float k = 1.0; // adjust for desired softness
        // apply compressino to all samples over threshold, scale the signal
        // with the makeup gain if comp is enabled to compensate for loss in
        // loudness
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
  // apply tone with a tilt function to the already logarithmic spaced bands for
  // musical effect
  for (int i = 0; i < numBands; ++i) {
    // tilt: -1 = dark, 0 = flat, +1 = bright
    float tilt = 1.0f;
    if (numBands > 1)
      // linear tilted function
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

// decides if the plugin should be processed in stereo or mono, if carrier input
// or the output are mono or the forceMono parameter is true, process in mono
void VocoderPluginAudioProcessor::monoOrStereo() {
  auto layout = getBusesLayout();
  isStereo = !(layout.getChannelSet(false, 0) ==
                   juce::AudioChannelSet::mono() || // output
               layout.getChannelSet(true, 1) ==
                   juce::AudioChannelSet::mono() || // carrier input
               parameters.getRawParameterValue("forceMono")->load());
}
//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new VocoderPluginAudioProcessor();
}
