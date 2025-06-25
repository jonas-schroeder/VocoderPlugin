/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginEditor.h"
#include "PluginProcessor.h"

//==============================================================================
VocoderPluginAudioProcessorEditor::VocoderPluginAudioProcessorEditor(
    VocoderPluginAudioProcessor &p)
    : AudioProcessorEditor(&p), audioProcessor(p) {
  // Make sure that before the constructor has finished, you've set the
  // editor's size to whatever you need it to be.
  setSize(630, 400);


  // Add all sliders
  int x = 20;
  int linearWidth = 15;
  int linearHeight = getHeight() - 130;
  int spacing = 80;
  addSlider("numBands", "Bands", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 64, 1);
  x += spacing;
  addSlider("vocoderGain", "Vocoder Gain", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 2, 0.01);
  x += spacing;
  addSlider("dryVoiceGain", "Dry Voice", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 2, 0.01);
  x += spacing;
  addSlider("dryCarrierGain", "Dry Carrier", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 2, 0.01);
  x += spacing;
  addSlider("tone", "Tone", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(-1, 1, 0.01);
  x += spacing;
  addSlider("temporalSmoothingAmount", "Temporal Smoothing", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 1, 0.01);
  x += spacing;
  addSlider("compThreshold", "Comp. Threshold", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 1, 0.01);
  x += spacing;
  addSlider("makeUpGain", "Make-up Gain", x, linearWidth, linearHeight);
  sliders[sliders.size() - 1]->slider.setRange(0, 1, 0.01);
}

void VocoderPluginAudioProcessorEditor::addSlider(const juce::String& paramID, const juce::String& labelText, int x, int linearWidth, int linearHeight)
{
    auto sliderWithLabel = std::make_unique<SliderWithLabel>();

    auto& slider = sliderWithLabel->slider;
    auto& label = sliderWithLabel->label;

    slider.setSliderStyle(juce::Slider::LinearBarVertical);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 90, 0);
    slider.setBounds(x, 50, linearWidth, linearHeight);
    slider.setPopupDisplayEnabled(true, false, this);
    addAndMakeVisible(slider);
    char strValue[5];
    label.setText(labelText, juce::dontSendNotification);
    label.setBounds(x-20, getHeight() - 60, 70, 50);
    addAndMakeVisible(label);

    sliderWithLabel->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.parameters, paramID, slider);

    sliders.push_back(std::move(sliderWithLabel));
}

VocoderPluginAudioProcessorEditor::~VocoderPluginAudioProcessorEditor() {}

//==============================================================================
void VocoderPluginAudioProcessorEditor::paint(juce::Graphics &g) {
  // (Our component is opaque, so we must completely fill the background with a
  // solid colour)
  // TODO add components
  g.fillAll(
      getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
  g.setColour(juce::Colours::white);
  g.setFont(15.0f);
  /*g.drawFittedText("Hello World scurr!", getLocalBounds(),
                   juce::Justification::centred, 1);*/
  g.drawFittedText("Vocoder Controls", getLocalBounds().removeFromTop(40), juce::Justification::centred, 1);
  DBG("Hit here!");
}

void VocoderPluginAudioProcessorEditor::resized() {
  // This is generally where you'll want to lay out the positions of any
  // subcomponents in your editor..
    int margin = 10;
    int labelWidth = 100;
    int sliderHeight = 30;
    int y = 40;

    for (auto& s : sliders)
    {
        s->label.setBounds(margin, y, labelWidth, sliderHeight);
        s->slider.setBounds(margin + labelWidth, y, getWidth() - labelWidth - 2 * margin, sliderHeight);
        y += sliderHeight + 10;
    }
}
