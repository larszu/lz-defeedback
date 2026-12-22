#include "RackComponent.h"

namespace lzrack
{

class MainWindow final : public juce::DocumentWindow
{
public:
    MainWindow (RackController& controller, juce::PropertiesFile* properties)
        : DocumentWindow (JUCE_APPLICATION_NAME_STRING, darkTheme().background,
                          juce::DocumentWindow::allButtons),
          props (properties)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new RackComponent (controller, properties), true);
        setResizable (true, false);
        setResizeLimits (420, 480, 5000, 3000);

        const auto saved = props != nullptr ? props->getValue ("window") : juce::String();
        if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
            centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    ~MainWindow() override
    {
        if (props != nullptr)
            props->setValue ("window", getWindowStateAsString());
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    juce::PropertiesFile* props = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

class RackApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "LZ Defeedback Rack";
        options.filenameSuffix = "settings";
        options.folderName = "LZ Defeedback";
        options.osxLibrarySubFolder = "Application Support";
        properties.setStorageParameters (options);
        auto* props = properties.getUserSettings();

        controller = std::make_unique<RackController>();

        if (props != nullptr)
            if (auto plugins = props->getXmlValue ("plugins"))
                controller->knownPlugins.recreateFromXml (*plugins);

        std::unique_ptr<juce::XmlElement> audioState;
        if (props != nullptr)
            audioState = props->getXmlValue ("audio");
        controller->start (audioState.get());

        bool loaded = false;
        if (props != nullptr)
        {
            const juce::File lastRack (props->getValue ("lastRack"));
            if (lastRack.existsAsFile())
                loaded = controller->load (lastRack).ok;
        }
        if (! loaded && controller->rack.numChannels() == 0)
            controller->addChannel ("Mikrofon 1");

        mainWindow = std::make_unique<MainWindow> (*controller, props);
    }

    void shutdown() override
    {
        if (auto* props = properties.getUserSettings())
        {
            if (controller != nullptr)
            {
                if (auto audioState = controller->deviceManager.createStateXml())
                    props->setValue ("audio", audioState.get());
                if (auto plugins = controller->knownPlugins.createXml())
                    props->setValue ("plugins", plugins.get());
            }
            mainWindow.reset();
            props->saveIfNeeded();
        }
        mainWindow.reset();
        controller.reset();
    }

    void systemRequestedQuit() override { quit(); }

private:
    juce::ApplicationProperties properties;
    std::unique_ptr<RackController> controller;
    std::unique_ptr<MainWindow> mainWindow;
};

} // namespace lzrack

START_JUCE_APPLICATION (lzrack::RackApplication)
