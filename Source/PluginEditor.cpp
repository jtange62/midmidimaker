#include "PluginEditor.h"

namespace midmaker
{

namespace
{
bool isSupportedAudioExtension(const juce::String& path)
{
    const auto ext = juce::File(path).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".mp3" || ext == ".flac"
        || ext == ".aif" || ext == ".aiff" || ext == ".ogg"
        || ext == ".m4a" || ext == ".wma";
}
} // namespace

MidMakerAudioProcessorEditor::MidMakerAudioProcessorEditor(MidMakerAudioProcessor& proc)
    : AudioProcessorEditor(&proc),
      processor(proc),
      topToolbar(proc),
      waveformHeader(proc),
      pianoRoll(proc),
      sidebar(proc)
{
    setLookAndFeel(&lookAndFeel);

    addAndMakeVisible(topToolbar);
    addAndMakeVisible(waveformHeader);
    addAndMakeVisible(pianoRoll);
    addAndMakeVisible(sidebar);

    topToolbar.onOpenAudioClicked = [this] { openAudioFileDialog(); };
    topToolbar.onExportMidiClicked = [this] { exportMidiFileDialog(); };
    waveformHeader.onDropZoneClicked = [this] { openAudioFileDialog(); };

    pianoRoll.onTimeViewChanged = [this](double pxPerSec, double scrollSec, int gutterW) {
        waveformHeader.setTimeView(pxPerSec, scrollSec, gutterW);
    };
    pianoRoll.onPlayheadChanged = [this] {
        waveformHeader.repaint();
    };
    waveformHeader.onPlayheadChanged = [this] {
        pianoRoll.repaint();
    };

    processor.onStateChanged = [this] {
        handleProcessorStateChanged();
    };

    setResizable(true, true);
    setResizeLimits(940, 600, 2560, 1600);
    setSize(1240, 780);

    handleProcessorStateChanged();
    pianoRoll.centerOnNotes();
    startTimerHz(30);
}

MidMakerAudioProcessorEditor::~MidMakerAudioProcessorEditor()
{
    stopTimer();
    processor.onStateChanged = nullptr;
    setLookAndFeel(nullptr);
}

void MidMakerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(Theme::bgRoot);

    // Bottom shortcut hint bar (22px)
    const auto footer = getLocalBounds().removeFromBottom(22);
    g.setColour(Theme::bgPanel);
    g.fillRect(footer);
    g.setColour(Theme::border);
    g.fillRect(footer.getX(), footer.getY(), footer.getWidth(), 1);

    g.setColour(Theme::textMuted);
    g.setFont(juce::FontOptions(10.8f));
    g.drawText("Space: Play/Stop   |   Double-Click Grid: Draw Note   |   Right-Click Note: Delete   |   Ctrl+Wheel: Zoom   |   Alt+Drag: Free Timing   |   Drag 'Drag MIDI to DAW' directly into your DAW",
               footer.reduced(12, 0),
               juce::Justification::centredLeft, true);
}

void MidMakerAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (!fileDragActive)
        return;

    auto b = getLocalBounds().toFloat().reduced(10.0f);
    g.setColour(Theme::bgRoot.withAlpha(0.76f));
    g.fillRoundedRectangle(b, 12.0f);
    g.setColour(Theme::accentCyan);
    g.drawRoundedRectangle(b, 12.0f, 2.5f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(24.0f).withStyle("Bold"));
    g.drawText("Drop Audio File to Transcribe with Basic Pitch AI",
               b.withTrimmedBottom(28.0f), juce::Justification::centred, false);

    g.setColour(Theme::accentCyan);
    g.setFont(juce::FontOptions(14.0f));
    g.drawText("Supports WAV, MP3, FLAC, AIFF, OGG, M4A  (100% local, zero cloud upload)",
               b.withTrimmedTop(28.0f), juce::Justification::centred, false);
}

void MidMakerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom(22); // Footer bar

    topToolbar.setBounds(area.removeFromTop(56));

    const int sidebarW = juce::jlimit(250, 300, area.getWidth() / 4);
    sidebar.setBounds(area.removeFromRight(sidebarW));

    waveformHeader.setBounds(area.removeFromTop(82));
    pianoRoll.setBounds(area);
}

bool MidMakerAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudioExtension(f))
            return true;
    return false;
}

void MidMakerAudioProcessorEditor::fileDragEnter(const juce::StringArray&, int, int)
{
    fileDragActive = true;
    repaint();
}

void MidMakerAudioProcessorEditor::fileDragExit(const juce::StringArray&)
{
    fileDragActive = false;
    repaint();
}

void MidMakerAudioProcessorEditor::filesDropped(const juce::StringArray& files, int, int)
{
    fileDragActive = false;
    repaint();

    for (const auto& f : files)
    {
        if (isSupportedAudioExtension(f))
        {
            juce::String err;
            if (!processor.loadAudioFile(juce::File(f), err))
            {
                juce::AlertWindow::showMessageBoxAsync(
                    juce::MessageBoxIconType::WarningIcon,
                    "MidMaker - Could Not Open Audio",
                    err);
            }
            break;
        }
    }
}

void MidMakerAudioProcessorEditor::openAudioFileDialog()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Select an audio file to transcribe to MIDI",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg;*.m4a;*.wma");

    const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync(chooserFlags, [this](const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (file.existsAsFile())
        {
            juce::String err;
            if (!processor.loadAudioFile(file, err))
            {
                juce::AlertWindow::showMessageBoxAsync(
                    juce::MessageBoxIconType::WarningIcon,
                    "MidMaker - Could Not Open Audio",
                    err);
            }
        }
    });
}

void MidMakerAudioProcessorEditor::exportMidiFileDialog()
{
    const auto defaultFile = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
        .getChildFile(juce::File::createLegalFileName(processor.getSourceName()) + ".mid");

    fileChooser = std::make_unique<juce::FileChooser>(
        "Export Standard MIDI File (.mid)",
        defaultFile,
        "*.mid");

    const auto chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting;
    fileChooser->launchAsync(chooserFlags, [this](const juce::FileChooser& fc) {
        auto target = fc.getResult();
        if (target != juce::File())
        {
            if (!target.hasFileExtension(".mid"))
                target = target.withFileExtension(".mid");

            if (!processor.exportMidiToFile(target))
            {
                juce::AlertWindow::showMessageBoxAsync(
                    juce::MessageBoxIconType::WarningIcon,
                    "MidMaker - Export Failed",
                    "Could not write MIDI file to " + target.getFullPathName());
            }
        }
    });
}

void MidMakerAudioProcessorEditor::handleProcessorStateChanged()
{
    const double audioDur = processor.getAudioDurationSec();
    if (std::abs(audioDur - lastLoadedAudioDur) > 1e-4)
    {
        lastLoadedAudioDur = audioDur;
        waveformHeader.rebuildPeaks();
    }

    const bool isNowTranscribing = processor.isTranscribing();
    const bool justFinishedTranscription = (wasTranscribing && !isNowTranscribing);
    wasTranscribing = isNowTranscribing;

    pianoRoll.syncFromProcessor(justFinishedTranscription);
    topToolbar.refreshFromProcessor();
    sidebar.refreshFromProcessor();
}

void MidMakerAudioProcessorEditor::timerCallback()
{
    if (processor.isRecording())
    {
        processor.drainRecordingFifo();
        waveformHeader.repaint();
        topToolbar.refreshFromProcessor();
    }

    const double curPlayhead = processor.getPlayheadSec();
    const bool playheadMoved = std::abs(curPlayhead - lastPaintedPlayheadSec) > 1e-4;
    if (processor.isPlaying() || playheadMoved)
    {
        lastPaintedPlayheadSec = curPlayhead;
        pianoRoll.followPlayheadIfNeeded();
        waveformHeader.repaint();
        pianoRoll.repaint();
    }
    else if (processor.isTranscribing())
    {
        topToolbar.refreshFromProcessor();
    }

    // Keep live audio-to-MIDI tuner meter & input level smooth at 30 Hz
    sidebar.refreshLiveMeter();
    if (processor.getLiveMidiSettings().enabled)
        pianoRoll.repaint();
}

} // namespace midmaker
