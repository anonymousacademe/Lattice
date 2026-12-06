// Dev tool: render the editor offscreen after striking the body, save PNGs.
// Lets the UI be checked on a headless machine (run under Xvfb on Linux).
#include "../Source/PluginProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    auto& lp = dynamic_cast<LatticeProcessor&> (*proc);
    const juce::File outDir (argc > 1 ? argv[1] : juce::File::getCurrentWorkingDirectory().getFullPathName());

    proc->setPlayConfigDetails (2, 2, 48000.0, 512);
    proc->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    ed->setSize (1180, 780);

    const int shapes[] = { 2, 1, 5, 0 };   // Square, Membrane, Cymbal, String
    for (int shape : shapes)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (lp.apvts.getParameter (ParamID::shape)))
            *p = shape;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400);   // geometry rebuild timer

        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 120), 0);
        for (int b = 0; b < 3; ++b)   // ~30 ms after the strike
        {
            buf.clear();
            proc->processBlock (buf, midi);
            midi.clear();
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (120);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = outDir.getChildFile ("ui_shape" + juce::String (shape) + ".png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());

        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        for (int b = 0; b < 400; ++b) { buf.clear(); proc->processBlock (buf, midi); midi.clear(); }
    }
    ed = nullptr;
    proc->releaseResources();
    return 0;
}
