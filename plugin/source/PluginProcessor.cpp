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
                      "forceVoiceInputMono", // parameterID
                      "ForceVoiceInputMono", // parameter name
                      false),                //
                  std::make_unique<juce::AudioParameterBool>(
                      "forceCarrierInputMono", // parameterID
                      "ForceCarrierInputMono", // parameter name
                      false),                  //
                  std::make_unique<juce::AudioParameterBool>(
                      "forceOutputMono", // parameterID
                      "ForceOutputMono", // parameter name
                      false),            //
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

  juce::dsp::ProcessSpec spec; // get inforation of the DAW configuration
                               // (sample rate, num channel...)
  spec.sampleRate = sampleRate;
  spec.maximumBlockSize = samplesPerBlock;
  spec.numChannels = getTotalNumOutputChannels();

  // todo update on change of parameters
  calculateNumChannelsToProcess();
  calculateBandBounds();

  // TODO update when more fifos
  for (auto &f : fifoVoice)
    std::fill(f.begin(), f.end(), 0.0f);
  for (auto &f : fifoCarrier)
    std::fill(f.begin(), f.end(), 0.0f);

  for (auto &d : fftDataVoice) {
    std::fill(d.begin(), d.end(), 0.0f);
  }
  for (auto &d : fftDataCarrier) {
    std::fill(d.begin(), d.end(), 0.0f);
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

  auto isMonoOrStereo = [](const juce::AudioChannelSet &set) {
    return set == juce::AudioChannelSet::mono() ||
           set == juce::AudioChannelSet::stereo();
  };

  // check if all Buses are either mono or stereo
  return isMonoOrStereo(layouts.getChannelSet(true, 0)) &&
         isMonoOrStereo(layouts.getChannelSet(true, 1)) &&
         isMonoOrStereo(layouts.getChannelSet(false, 0));
}
#endif

void VocoderPluginAudioProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                               juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;
  auto totalNumInputChannels = getTotalNumInputChannels();
  auto totalNumOutputChannels = getTotalNumOutputChannels();
  auto numSamples = buffer.getNumSamples();
  // In case we have more outputs than inputs, this code clears any output
  // channels that didn't contain input data, (because these aren't
  // guaranteed to be empty - they may contain garbage).
  // This is here to avoid people getting screaming feedback
  // when they first compile a plugin, but obviously you don't need to keep
  // this code if your algorithm always overwrites all the output channels.
  for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
    buffer.clear(i, 0, buffer.getNumSamples());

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
  if (numChannelsToProcess.voiceInput == 1 && voiceInput.getNumChannels() > 1) {
    convertToMono(voiceInput);
  }
  if (numChannelsToProcess.carrierInput == 1 &&
      carrierInput.getNumChannels() > 1) {
    convertToMono(carrierInput);
  }

  for (int sampleIndex = 0; sampleIndex < numSamples; ++sampleIndex) {
    pushNextSampleIntoFifo(sampleIndex, block);
  }

  // Process in blocks of fftHop
  // FFT
  std::vector<std::complex<float>> voiceFFT(fftSize);
  std::vector<std::complex<float>> carrierFFT(fftSize);
  std::vector<float> voiceFFTData(2 * fftSize, 0.0f);
  std::vector<float> carrierFFTData(2 * fftSize, 0.0f);

  std::copy(voiceBlock.begin(), voiceBlock.end(), voiceFFTData.begin());
  std::copy(carrierBlock.begin(), carrierBlock.end(), carrierFFTData.begin());

  fft.performRealOnlyForwardTransform(voiceFFTData.data());
  fft.performRealOnlyForwardTransform(carrierFFTData.data());

  // Convert to complex
  for (int i = 0; i < fftSize / 2; ++i) {
    voiceFFT[i] =
        std::complex<float>(voiceFFTData[2 * i], voiceFFTData[2 * i + 1]);
    carrierFFT[i] =
        std::complex<float>(carrierFFTData[2 * i], carrierFFTData[2 * i + 1]);
  }

  // Vocoder: apply envelope of voice to carrier in each band
  std::vector<std::complex<float>> vocodedFFT(fftSize / 2);
  for (int band = 0; band < numBands; ++band) {
    int low = bandBounds[band];
    int high = bandBounds[band + 1];
    float voiceEnergy = 0.0f;
    // RMS calculation for voice energy in this band
    for (int i = low; i < high; ++i)
      voiceEnergy += std::norm(voiceFFT[i]);
    voiceEnergy = std::sqrt(voiceEnergy / std::max(1, high - low));

    for (int i = low; i < high; ++i)
      vocodedFFT[i] = carrierFFT[i] * voiceEnergy;
  }

  // Copy back to FFT data array
  for (int i = 0; i < fftSize / 2; ++i) {
    carrierFFTData[2 * i] = vocodedFFT[i].real();
    carrierFFTData[2 * i + 1] = vocodedFFT[i].imag();
  }

  // Inverse FFT
  fft.performRealOnlyInverseTransform(carrierFFTData.data());

  // Overlap-add to output
  for (int i = 0; i < fftSize; ++i) {
    float dry = dryVoiceGain * voiceBlock[i] + dryCarrierGain * carrierBlock[i];
    float wet = carrierFFTData[i] / fftSize;
    float outSample = bypass ? dry : wet + dry;
    output.setSample(0, start + i, outSample);
    if (output.getNumChannels() > 1)
      output.setSample(1, start + i, outSample);
  }
}
// if (forceCarrierInputMono || !isCarrierInputChannelStereo ||
//     forceOutputMono || !isOutputChannelStereo) {
//   // process just one (first) channel if carrier input is (or is forced)
//   // mono or when output is (or is forced) mono
//   for (int sample = 0; sample < numSamples; ++sample) {
//     pushNextSampleIntoFifo(block.getSample(0, sample), 0);
//   }
// } else {
//   // process two channels
//   auto carrierBlockLeft = block.getSingleChannelBlock(0);
//   auto carrierBlockRight = block.getSingleChannelBlock(1);
// }
//
// for (int channel = 0; channel < totalNumInputChannels; ++channel) {
//  auto *channelData = buffer.getWritePointer(channel);
//
//  auto carrierBlockLeft = block.getSingleChannelBlock(0);
//  auto carrierBlockRight = block.getSingleChannelBlock(1);

// if (bufferToFill.buffer->getNumChannels() > 0)
//   for (int sample = 0; sample < numSamples; ++sample) {
//     this->pushNextSampleIntoFifo(block.getSample(0, sample));
//   }
// {

// if (forceCarrierInputMono || !isCarrierInputChannelStereo) {
//   // process just one (first) channel
//   auto carrierBlockLeft = block.getSingleChannelBlock(0);
//
//} else {
//  // process two channels
//  auto carrierBlockLeft = block.getSingleChannelBlock(0);
//  auto carrierBlockRight = block.getSingleChannelBlock(1);
//}
// ..do something to the data...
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
      result.push_back(newVal);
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
  bandBounds.push_back(0);
  auto logSpace = getLogSpace(
      1, fftSize, parameters.getRawParameterValue("numBands")->load());
  // decrement because in logSpace there is no zero value
  for (auto x : logSpace) {
    x--;
    bandBounds.push_back(x);
  }
}

void VocoderPluginAudioProcessor::pushNextSampleIntoFifo(
    int sampleIndex, juce::dsp::AudioBlock<float> &block) {
  // push samples to voice buffer
  for (int channel = 0; channel < numChannelsToProcess.voiceInput; ++channel) {
    fifoVoice[channel][fifoIndex] = block.getSample(channel, sampleIndex);
  }
  // push samples to carrier buffer
  for (int channel = 0; channel < numChannelsToProcess.carrierInput;
       ++channel) {
    // When retrieving sample from block add number of voice channels to current
    // channel
    fifoCarrier[channel][fifoIndex] =
        block.getSample(channel + numChannelsToProcess.voiceInput, sampleIndex);
  }
  fifoIndex = (fifoIndex + 1) % fftSize;
  hopCounter++;
  if (hopCounter >= hopSize) {
    for (int i = 0; i < fftSize; ++i) {
      int idx = (fifoIndex + i) % fftSize;
      for (int channel = 0; channel < numChannelsToProcess.voiceInput;
           ++channel) {
        fftDataVoice[channel][i] = fifoVoice[channel][idx];
      }
      for (int channel = 0; channel < numChannelsToProcess.carrierInput;
           ++channel) {
        fftDataCarrier[channel][i] = fifoCarrier[channel][idx];
      }
    }
    // TODO do here the fft and modulation and inverse fft
    for (int channel = 0; channel < numChannelsToProcess.voiceInput;
         ++channel) {
      window.multiplyWithWindowingTable(fftDataVoice[channel].data(), fftSize);
      // check if its 1024 + 1 samples
      fft.performFrequencyOnlyForwardTransform(fftDataVoice[channel].data(),
                                               true);
      calculateBandGains(fftDataVoice[channel]);
      // TODO make voice input mono always or sum it to mono if it is stereo
    }
    hopCounter = 0;
  }
}

// void VocoderPluginAudioProcessor::pushNextSampleIntoFifo(float sample,
//                                                          int channel) {
//   // if the fifo contains enough data, set a flag to say
//   // that the next line should now be rendered..
//   if (fifoIndex[channel] == fftSize) {
//     if (!nextFFTBlockReady[channel]) {
//       std::fill(fftData[channel].begin(), fftData[channel].end(), 0.0f);
//       std::copy(fifo[channel].begin(), fifo[channel].end(),
//                 fftData[channel].begin());
//       nextFFTBlockReady[channel] = true;
//     }
//     fifoIndex[channel] = 0;
//   }
//   fifo[channel][(size_t)fifoIndex[channel]++] = sample;
// }
//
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

void VocoderPluginAudioProcessor::calculateBandGains() {}

void VocoderPluginAudioProcessor::calculateNumChannelsToProcess() {
  auto layout = getBusesLayout();

  bool outputIsMono =
      layout.getChannelSet(false, 0) == juce::AudioChannelSet::mono();
  bool forceOutputMono =
      parameters.getRawParameterValue("forceOutputMono")->load();

  bool voiceInputIsMono =
      layout.getChannelSet(true, 0) == juce::AudioChannelSet::mono();
  bool forceVoiceInputMono =
      parameters.getRawParameterValue("forceVoiceInputMono")->load();

  bool carrierInputIsMono =
      layout.getChannelSet(true, 1) == juce::AudioChannelSet::mono();
  bool forceCarrierInputMono =
      parameters.getRawParameterValue("forceCarrierInputMono")->load();

  // If output is mono, or forced mono, or both inputs are mono/forced mono,
  // process everything in mono
  if (outputIsMono || forceOutputMono ||
      ((voiceInputIsMono || forceVoiceInputMono) &&
       (carrierInputIsMono || forceCarrierInputMono))) {
    numChannelsToProcess = {1, 1, 1};
  } else {
    numChannelsToProcess = {
        2, (voiceInputIsMono || forceVoiceInputMono) ? 1 : 2,
        (carrierInputIsMono || forceCarrierInputMono) ? 1 : 2};
  }
}
//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new VocoderPluginAudioProcessor();
}
