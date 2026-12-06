// Dev tool: render the editor offscreen after striking the body, save PNGs.
// Lets the UI be checked on a headless machine (run under Xvfb on Linux).
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    auto& lp = dynamic_cast<LatticeProcessor&> (*proc);
    const juce::File outDir (argc > 1 ? argv[1] : juce::File::getCurrentWorkingDirectory().getFullPathName());

    proc->setPlayConfigDetails (2, 2, 48000.0, 512);
    proc->prepareToPlay (48000.0, 512);

    if (argc > 2 && juce::String (argv[2]) == "--render")
    {
        // Render a short phrase through every factory preset to WAV.
        for (int pr = 0; pr < proc->getNumPrograms(); ++pr)
        {
            proc->setCurrentProgram (pr);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);   // geometry rebuild
            proc->reset();
            const bool resonator = lp.apvts.getRawParameterValue (ParamID::playMode)->load() > 0.5f;
            const double fs = 48000.0;
            const int block = 512, total = (int) (fs * 9.0);
            struct N { double on, off; int note; int vel; };
            const std::vector<N> phrase { { 0.0, 0.7, 45, 110 }, { 0.9, 1.6, 52, 90 }, { 1.8, 2.5, 48, 100 }, { 2.7, 3.4, 55, 85 },
                                          { 3.6, 4.3, 57, 105 }, { 4.5, 6.6, 45, 120 }, { 4.5, 6.6, 52, 100 } };
            juce::AudioBuffer<float> out (2, total), buf (2, block);
            unsigned rng = 1u;
            for (int pos = 0; pos < total; pos += block)
            {
                const int n = juce::jmin (block, total - pos);
                buf.setSize (2, n, false, false, true);
                buf.clear();
                juce::MidiBuffer midi;
                if (resonator)
                {
                    // A little drum-machine pattern of noise bursts and clicks as the input.
                    for (int i = 0; i < n; ++i)
                    {
                        const double t = (pos + i) / fs;
                        const double beat = std::fmod (t, 0.5);
                        rng = rng * 1664525u + 1013904223u;
                        const float noise = (float) (rng >> 9) / (float) (1u << 23) * 2.0f - 1.0f;
                        float x = 0.0f;
                        if (t < 7.0)
                        {
                            if (beat < 0.004) x += 0.9f;                                    // kick click
                            if (std::fmod (t + 0.25, 1.0) < 0.06) x += 0.4f * noise * (float) (1.0 - std::fmod (t + 0.25, 1.0) / 0.06);
                            if (std::fmod (t, 0.125) < 0.01) x += 0.08f * noise;            // hats
                        }
                        buf.setSample (0, i, x);
                        buf.setSample (1, i, x);
                    }
                }
                else
                {
                    for (const auto& e : phrase)
                    {
                        const int on = (int) (e.on * fs) - pos, off = (int) (e.off * fs) - pos;
                        if (on >= 0 && on < n)  midi.addEvent (juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel), on);
                        if (off >= 0 && off < n) midi.addEvent (juce::MidiMessage::noteOff (1, e.note), off);
                    }
                }
                proc->processBlock (buf, midi);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, buf, c, 0, n);
                if (std::getenv ("DBG") != nullptr && pr == std::atoi (std::getenv ("DBG")) && (pos / block) % 19 == 0)
                {
                    const auto lpos = lp.getEngine().getLivePositions();
                    std::printf ("  t=%.2f pk=%.3f voices=%d ex=%.2f,%.2f\n", pos / fs, buf.getMagnitude (0, 0, n),
                                 lp.getEngine().getActiveVoices(), lpos.exX, lpos.exY);
                }
            }
            const auto name = proc->getProgramName (pr).replaceCharacters (" :()", "____").removeCharacters ("_").isEmpty()
                                  ? juce::String (pr) : proc->getProgramName (pr);
            auto safe = juce::String (pr + 1).paddedLeft ('0', 2) + "_" + name.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ").trim().replaceCharacter (' ', '_');
            auto f = outDir.getChildFile (safe + ".wav");
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.release(), fs, 2, 24, {}, 0));
            w->writeFromAudioSampleBuffer (out, 0, total);
            std::printf ("wrote %s  peak %.1f dB\n", f.getFullPathName().toRawUTF8(),
                         juce::Decibels::gainToDecibels (out.getMagnitude (0, total)));
        }
        return 0;
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    ed->setSize (1200, 800);

    struct Shot { int preset, tab; };   // tab = which LFO the modulation section shows
    const Shot shots[] = { { 1, 0 }, { 5, 1 }, { 3, 0 }, { 6, 1 }, { 7, 0 } };
    for (const auto& sh : shots)
    {
        proc->setCurrentProgram (sh.preset);
        dynamic_cast<LatticeEditor&> (*ed).showLfo (sh.tab);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (400);   // geometry rebuild timer

        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 45, (juce::uint8) 110), 0);
        for (int b = 0; b < 30; ++b)   // ~0.3 s into a held note
        {
            buf.clear();
            proc->processBlock (buf, midi);
            midi.clear();
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = outDir.getChildFile ("ui_preset" + juce::String (sh.preset) + ".png");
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
