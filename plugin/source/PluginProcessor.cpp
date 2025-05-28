/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
VocoderPluginAudioProcessor::VocoderPluginAudioProcessor()
    : AudioProcessor(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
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
                  std::make_unique<juce::AudioParameterInt>(
                      "numBands",        // parameterID
                      "Number of bands", // parameter name
                      0,                 // minimum value
                      64,  // maximum value TODO adaptive max value
                      32), // default value
                  std::make_unique<juce::AudioParameterChoice>(
                      "bandGroupingType",   // parameterID
                      "Band grouping type", // parameter name
                      juce::StringArray{"logarithmic", "linear"}, // choices
                      0 // default index
                      ),
                  std::make_unique<juce::AudioParameterChoice>(
                      "gainShapingType",                      // parameterID
                      "Gain shaping type",                    // parameter name
                      juce::StringArray{"none", "normalize"}, // choices
                      0                                       // default index
                      )})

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

  // TODO sampel rate change handling, samples üper blck
}

void VocoderPluginAudioProcessor::releaseResources() {
  // When playback stops, you can use this as an opportunity to free up any
  // spare memory, etc.
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool VocoderPluginAudioProcessor::isBusesLayoutSupported(
    const BusesLayout &layouts) const {
#if JucePlugin_IsMidiEffect
  juce::ignoreUnused(layouts);
  return true;
#else
  // This is the place where you check if the layout is supported.
  // In this template code we only support mono or stereo.
  // Some plugin hosts, such as certain GarageBand versions, will only
  // load plugins that support stereo bus layouts.
  if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono() &&
      layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
    return false;

  // This checks if the input layout matches the output layout
#if !JucePlugin_IsSynth
  if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
    return false;
#endif

  return true;
#endif
}
#endif

void VocoderPluginAudioProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                               juce::MidiBuffer &midiMessages) {
  juce::ScopedNoDenormals noDenormals;
  auto totalNumInputChannels = getTotalNumInputChannels();
  auto totalNumOutputChannels = getTotalNumOutputChannels();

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
  for (int channel = 0; channel < totalNumInputChannels; ++channel) {
    auto *channelData = buffer.getWritePointer(channel);

    // ..do something to the data...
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

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new VocoderPluginAudioProcessor();
}
