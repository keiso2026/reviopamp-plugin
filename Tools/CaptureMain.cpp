// UI capture tool (template): renders the editor without a window
// frame to ui-capture.png in the CURRENT directory. Build with
// -DREVIOPAMP_BUILD_CAPTURE=ON, run the console app from the
// project folder, then present ui-capture.png in the plugin's chat
// and check it for layout overflow / overlap / clipped labels
// (standing rule, 2026-12-07 - applies to every plugin).
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    ReviOpAmpAudioProcessor processor;
    processor.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    if (editor == nullptr) { std::fprintf (stderr, "no editor\n"); return 1; }
    editor->setVisible (true);
    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), false, 2.0f);
    juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile ("ui-capture.png");
    if (argc > 1) out = juce::File (argv[1]);
    juce::PNGImageFormat png;
    juce::FileOutputStream stream (out);
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream)) { std::fprintf (stderr, "could not write %s\n", out.getFullPathName().toRawUTF8()); return 1; }
    std::printf ("wrote %s (%d x %d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
