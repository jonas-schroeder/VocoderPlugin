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
                 {std::make_unique<juce::AudioParameterFloat>(
                      "dryVoiceGain",   // parameterID
                      "Dry voice gain", // parameter name
                      0.0f,             // minimum value
                      1.0f,             // maximum value
                      0.0f),            // default value
                  std::make_unique<juce::AudioParameterFloat>(
                      "dryCarrierGain",   // parameterID
                      "Dry carrier gain", // parameter name
                      0.0f,               // minimum value
                      1.0f,               // maximum value
                      0.0f),              // default value
                  std::make_unique<juce::AudioParameterBool>(
                      "bypass", // parameterID
                      "Bypass", // parameter name
                      false),   // default value
                  std::make_unique<juce::AudioParameterBool>(
                      "forceMono", // parameterID
                      "ForceMono", // parameter name
                      false),      //
                  std::make_unique<juce::AudioParameterInt>(
                      "numBands",        // parameterID
                      "Number of bands", // parameter name
                      0,                 // minimum value
                      64,  // maximum value TODO adaptive max value
                      32), // default value
                  std::make_unique<juce::AudioParameterChoice>(
                      "gainShapingType",                      // parameterID
                      "Gain shaping type",                    // parameter name
                      juce::StringArray{"none", "normalize"}, // choices
                      0                                       // default index
                      )}),
      fft(fftOrder), window(fftSize, juce::dsp::WindowingFunction<float>::hann)

{}

VocoderPluginAudioProcessor::~VocoderPluginAudioProcessor() {}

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

//==============================================================================
void VocoderPluginAudioProcessor::prepareToPlay(double sampleRate,
                                                int samplesPerBlock) {
  // Use this method as the place to do any pre-playback
  // initialisation that you need..

  // TODO hanfel bus layout changes here and check if it works while playing
  // TODO use mono with adding both channels instead of using just one

  // juce::dsp::ProcessSpec spec; // get inforation of the DAW configuration
  //                              // (sample rate, num channel...)
  // spec.sampleRate = sampleRate;
  // spec.maximumBlockSize = samplesPerBlock;
  // spec.numChannels = getTotalNumOutputChannels();

  // todo update on change of parameters
  monoOrStereo();
  calculateBandBounds();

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
  bool carrierStereoOrMono = carrierInputSet == juce::AudioChannelSet::mono() ||
                             carrierInputSet == juce::AudioChannelSet::stereo();

  auto outputSet = layouts.getChannelSet(false, 0);
  bool outputStereoOrMono = outputSet == juce::AudioChannelSet::mono() ||
                            outputSet == juce::AudioChannelSet::stereo();

  return voiceStereoOrMono && carrierStereoOrMono && outputStereoOrMono;
  // auto isMonoOrStereo = [](const juce::AudioChannelSet &set) {
  //   return set == juce::AudioChannelSet::mono() ||
  //          set == juce::AudioChannelSet::stereo();
  // };

  // check if all Buses are either mono or stereo
  // auto a = isMonoOrStereo(layouts.getChannelSet(true, 0)) &&
  //         isMonoOrStereo(layouts.getChannelSet(true, 1)) &&
  //         isMonoOrStereo(layouts.getChannelSet(false, 0));
  // return a;
  // return isMonoOrStereo(layouts.getChannelSet(true, 0)) &&
  //        isMonoOrStereo(layouts.getChannelSet(true, 1)) &&
  //        isMonoOrStereo(layouts.getChannelSet(false, 0));
}
#endif

void VocoderPluginAudioProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                               juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;
  // auto totalNumInputChannels = getTotalNumInputChannels();
  // auto totalNumOutputChannels = getTotalNumOutputChannels();

  auto numSamples = buffer.getNumSamples();
  // In case we have more outputs than inputs, this code clears any output
  // channels that didn't contain input data, (because these aren't
  // guaranteed to be empty - they may contain garbage).
  // This is here to avoid people getting screaming feedback
  // when they first compile a plugin, but obviously you don't need to keep
  // this code if your algorithm always overwrites all the output channels.
  // for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
  //  buffer.clear(i, 0, buffer.getNumSamples());

  // This is the place where you'd normally do the guts of your plugin's
  // audio processing...
  // Make sure to reset the state if your inner loop is processing
  // the samples and the outer loop is handling the channels.
  // Alternatively, you can process the samples with the channels
  // interleaved by keeping the same state.

  juce::dsp::AudioBlock<float> block(buffer);

  // Get parameter values
  float dryVoiceGain = parameters.getRawParameterValue("dryVoiceGain")->load();
  float dryCarrierGain =
      parameters.getRawParameterValue("dryCarrierGain")->load();
  bool bypass = parameters.getRawParameterValue("bypass")->load();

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
      output.setSample(0, numSamplesWrittenToOutput,
                       outputBuffer[0][outputBufferIndex]);
      outputBuffer[0][outputBufferIndex] = 0.0f; // Clear after reading
      if (isStereo) {
        output.setSample(1, numSamplesWrittenToOutput,
                         outputBuffer[1][outputBufferIndex]);
        outputBuffer[1][outputBufferIndex] = 0.0f;
      }
      outputBufferIndex = (outputBufferIndex + 1) % fftSize;
      ++numSamplesWrittenToOutput;
      --numOutputBufferSamplesReady;
    }
  }
}

// for (int i = 0; i < numSamples; ++i) {
//
//  // float dry = dryVoiceGain * voiceInput.getSample(0, i) +
//  //             dryCarrierGain * carrierInput.getSample(0, i);
//  output.setSample(0, i, outputBuffer[0][outputBufferIndex]);
//  outputBuffer[0][outputBufferIndex] = 0.0f; // Clear after reading
//  if (isStereo) {
//    output.setSample(1, i, outputBuffer[1][outputBufferIndex]);
//    outputBuffer[1][outputBufferIndex] = 0.0f;
//  }
//  outputBufferIndex = (outputBufferIndex + 1) % fftSize;
//}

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

std::vector<int> VocoderPluginAudioProcessor::getLogSpace(int lowerBound,
                                                          int UpperBound,
                                                          int num) {
  std::vector<int> result;
  result.reserve(num);
  double step = (log10(UpperBound) - log10(lowerBound)) / num;
  std::cout << step << "\n";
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
  int A = 0;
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
    // TODO do here the fft and modulation and inverse fft
    window.multiplyWithWindowingTable(fftDataVoice.data(), fftSize);
    // check if its 1024 + 1 samples
    fft.performFrequencyOnlyForwardTransform(fftDataVoice.data(), true);
    calculateBandGains();
    //    TODO smooth spectrum?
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
    // Overlap-add output with gain compensation for overlap
    // Calculate overlap factor (number of overlapping windows)
    // float overlapGain = float(hopSize) / float(fftSize);

    // for (int i = 0; i < fftSize; ++i) {
    //   // Output buffer is a ring buffer, add with overlap
    //   // TODO correct usage of input buffer index
    //   // TODO clear before adding?
    //   int outIdx = (inputBufferIndex + i - hopSize + fftSize) % fftSize;
    //   if (i < hopSize) {
    //     outputBuffer[0][outIdx] += fftDataCarrier[0][i];
    //   } else {
    //     outputBuffer[0][outIdx] = fftDataCarrier[0][i];
    //   }
    //   if (isStereo) {
    //     if (i < hopSize) {
    //       outputBuffer[1][outIdx] += fftDataCarrier[1][i];
    //     } else {
    //       outputBuffer[1][outIdx] = fftDataCarrier[1][i];
    //     }
    //   }
    // }
    for (int i = 0; i < fftSize; ++i) {
      // Output buffer is a ring buffer, add with overlap
      // TODO correct usage of input buffer index
      // TODO clear before adding?
      // int outIdx = (inputBufferIndex + i - hopSize + fftSize) % fftSize;
      if (numOutputBufferSamplesReady != 0) {
        std::cout << "ERROR not all outputbuffer samples used\n";
      }
      if (i < hopSize) {
        outputBuffer[0][outputBufferIndex] +=
            fftDataCarrier[0][i] / float(fftSize);
      } else {
        outputBuffer[0][outputBufferIndex] =
            fftDataCarrier[0][i] / float(fftSize);
      }
      if (isStereo) {
        if (i < hopSize) {
          outputBuffer[1][outputBufferIndex] +=
              fftDataCarrier[1][i] / float(fftSize);
        } else {
          outputBuffer[1][outputBufferIndex] =
              fftDataCarrier[1][i] / float(fftSize);
        }
      }
      outputBufferIndex = (outputBufferIndex + 1) % fftSize;
    }
    numOutputBufferSamplesReady = fftSize / 2;
    hopCounter = 0;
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
  bandGains.resize(0);
  for (int i = 0; i < bandBounds.size() - 1; ++i) {
    float sumOfSquares = 0;
    // loop over fftData of one band
    for (int freqBin = bandBounds[i]; freqBin < bandBounds[i + 1]; ++freqBin) {
      sumOfSquares += fftDataVoice[freqBin] * fftDataVoice[freqBin];
    }
    float rms = sqrt(sumOfSquares / (bandBounds[i + 1] - bandBounds[i]));
    bandGains.push_back(rms);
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
