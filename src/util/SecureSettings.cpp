#include "SecureSettings.h"

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace vocalcloner
{

juce::File SecureSettings::getDefaultConfigFile()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("DJ101_VocalCloner");
    dir.createDirectory();
    return dir.getChildFile ("config.json");
}

LocalUserConfig SecureSettings::load (const juce::File& file)
{
    LocalUserConfig cfg;
    if (! file.existsAsFile())
        return cfg;

    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    if (auto* obj = parsed.getDynamicObject())
    {
        if (obj->hasProperty ("kitsApiKey"))             cfg.kitsApiKey = obj->getProperty ("kitsApiKey").toString();
        if (obj->hasProperty ("elevenLabsApiKey"))       cfg.elevenLabsApiKey = obj->getProperty ("elevenLabsApiKey").toString();
        if (obj->hasProperty ("customApiKey"))           cfg.customApiKey = obj->getProperty ("customApiKey").toString();
        if (obj->hasProperty ("customEndpointUrl"))      cfg.customEndpointUrl = obj->getProperty ("customEndpointUrl").toString();
        if (obj->hasProperty ("dj101AccountEmail"))      cfg.dj101AccountEmail = obj->getProperty ("dj101AccountEmail").toString();
        if (obj->hasProperty ("dj101SessionToken"))      cfg.dj101SessionToken = obj->getProperty ("dj101SessionToken").toString();
        if (obj->hasProperty ("kitsBaseUrl"))            cfg.kitsBaseUrl = obj->getProperty ("kitsBaseUrl").toString();
        if (obj->hasProperty ("elevenLabsBaseUrl"))      cfg.elevenLabsBaseUrl = obj->getProperty ("elevenLabsBaseUrl").toString();
        if (obj->hasProperty ("elevenLabsOutputFormat")) cfg.elevenLabsOutputFormat = obj->getProperty ("elevenLabsOutputFormat").toString();
    }

    return cfg;
}

bool SecureSettings::save (const LocalUserConfig& config, const juce::File& file)
{
    file.getParentDirectory().createDirectory();

    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty ("kitsApiKey", config.kitsApiKey);
    obj->setProperty ("elevenLabsApiKey", config.elevenLabsApiKey);
    obj->setProperty ("customApiKey", config.customApiKey);
    obj->setProperty ("customEndpointUrl", config.customEndpointUrl);
    obj->setProperty ("dj101AccountEmail", config.dj101AccountEmail);
    obj->setProperty ("dj101SessionToken", config.dj101SessionToken);
    obj->setProperty ("kitsBaseUrl", config.kitsBaseUrl);
    obj->setProperty ("elevenLabsBaseUrl", config.elevenLabsBaseUrl);
    obj->setProperty ("elevenLabsOutputFormat", config.elevenLabsOutputFormat);

    const juce::var root (obj.release());
    const bool ok = file.replaceWithText (juce::JSON::toString (root, false));

#if ! JUCE_WINDOWS
    if (ok)
        ::chmod (file.getFullPathName().toRawUTF8(), 0600);
#endif

    return ok;
}

} // namespace vocalcloner
