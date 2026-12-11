// Minimal OpenFX host for the describe test (describe_plugins.sh), on openfx's HostSupport: loads
// every plug-in found in OFX_PLUGIN_PATH, runs kOfxActionLoad, kOfxActionDescribe and
// kOfxImageEffectActionDescribeInContext (Filter if the plug-in supports it, else General) on
// each, and fails if any plug-in cannot be described or if the number of plug-ins is not argv[1].
//
// stdout: a PLUGIN line per plug-in (identifier, version, menu group and label, tab-separated),
// the DESCRIBE_FAILED lines and the summary line; stderr: the plug-ins' messages.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "ofxhPluginCache.h"
#include "ofxhPropertySuite.h"
#include "ofxhImageEffectAPI.h"
#include "ofxhImageEffect.h"

using namespace OFX::Host;

class DescribeHost : public ImageEffect::Host
{
public:
    DescribeHost() { _properties.setStringProperty(kOfxPropName, "net.sf.openfx.gmic.describe_plugins"); }
    // (no instances: the test only describes)
    ImageEffect::Instance* newInstance(void*, ImageEffect::ImageEffectPlugin*, ImageEffect::Descriptor&, const std::string&) override { return nullptr; }
    ImageEffect::Descriptor* makeDescriptor(ImageEffect::ImageEffectPlugin* p) override { return new ImageEffect::Descriptor(p); }
    ImageEffect::Descriptor* makeDescriptor(const ImageEffect::Descriptor& r, ImageEffect::ImageEffectPlugin* p) override { return new ImageEffect::Descriptor(r, p); }
    ImageEffect::Descriptor* makeDescriptor(const std::string& b, ImageEffect::ImageEffectPlugin* p) override { return new ImageEffect::Descriptor(b, p); }
    OfxStatus vmessage(const char*, const char*, const char* f, va_list a) override { std::vfprintf(stderr, f, a); std::fputc('\n', stderr); return kOfxStatOK; }
    OfxStatus setPersistentMessage(const char*, const char*, const char*, va_list) override { return kOfxStatOK; }
    OfxStatus clearPersistentMessage() override { return kOfxStatOK; }
    bool pluginSupported(ImageEffect::ImageEffectPlugin*, std::string&) const override { return true; }
    Memory::Instance* newMemoryInstance(size_t) override { return nullptr; }
};

int main(int argc, char** argv)
{
    const int expected = argc > 1 ? std::atoi(argv[1]) : -1;

    PluginCache::getPluginCache()->setCacheVersion("gmicLegacyDescribePluginsV1");
    DescribeHost host;
    ImageEffect::PluginCache cache(&host);
    cache.registerInCache(*PluginCache::getPluginCache());
    PluginCache::getPluginCache()->scanPluginFiles();

    const std::vector<ImageEffect::ImageEffectPlugin*>& plugins = cache.getPlugins();
    int ok = 0, failed = 0;
    for (size_t i = 0; i < plugins.size(); ++i) {
        const std::string id = plugins[i]->getIdentifier();
        const ImageEffect::Descriptor& desc = plugins[i]->getDescriptor();
        std::printf("PLUGIN\t%s\t%d.%d\t%s\t%s\n", id.c_str(), plugins[i]->getVersionMajor(), plugins[i]->getVersionMinor(),
                    desc.getPluginGrouping().c_str(), desc.getLabel().c_str());
        const std::set<std::string>& contexts = plugins[i]->getContexts();
        std::string context;
        if (contexts.count(kOfxImageEffectContextFilter)) {
            context = kOfxImageEffectContextFilter;
        } else if (contexts.count(kOfxImageEffectContextGeneral)) {
            context = kOfxImageEffectContextGeneral;
        }
        if (!context.empty() && plugins[i]->getContext(context)) {
            ++ok;
        } else {
            ++failed;
            std::printf("DESCRIBE_FAILED %s (context: %s)\n", id.c_str(), context.empty() ? "no Filter or General context" : context.c_str());
        }
    }
    std::printf("plugins=%zu described=%d failed=%d\n", plugins.size(), ok, failed);
    PluginCache::clearPluginCache();

    if (failed > 0 || (expected >= 0 && static_cast<int>(plugins.size()) != expected)) {
        std::printf("FAIL: expected %d plug-ins and no describe failures\n", expected);
        return 1;
    }
    return 0;
}
