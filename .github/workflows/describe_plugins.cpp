// Minimal OpenFX host for the describe test (describe_plugins.sh): loads every plug-in found in
// OFX_PLUGIN_PATH, runs kOfxActionLoad, kOfxActionDescribe and
// kOfxImageEffectActionDescribeInContext (Filter if the plug-in supports it, else General) on each,
// and fails if any plug-in cannot be described or if fewer than argv[1] plug-ins were found.
//
// Environment: DESCRIBE_HOST_NAME, DESCRIBE_HOST_IS_NATRON, DESCRIBE_NO_OFXSETHOST (see DescribeHost).
// stderr: a PLUGIN, a VERSION, a GROUPING and a RENDERINFO line per plug-in, an OBSOLETE line per
// plug-in hidden from the host's menus (kOfxImageEffectPluginPropObsolete), and a PUSHBUTTON line
// per push button (describe_plugins.sh reads them),
// and the plug-ins' messages; stdout: the DESCRIBE_FAILED lines and the summary line.
// Duplicate param/clip definitions are rejected by HostSupport with kOfxStatErrExists:
// describe_plugins.sh builds HostSupport with small patches that log them as DUPLICATE_PARAM /
// DUPLICATE_CLIP on stderr, and fails if any appear.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <set>
#include <string>
#include <vector>

#include "ofxhPluginCache.h"
#include "ofxhPropertySuite.h"
#include "ofxhImageEffectAPI.h"
#include "ofxhImageEffect.h"

using namespace OFX::Host;

// text with backslash, tab, CR and LF escaped as \\, \t, \r and \n: one field of a one-line log entry
static std::string escaped(const std::string& text)
{
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '\t': out += "\\t"; break;
        case '\r': out += "\\r"; break;
        case '\n': out += "\\n"; break;
        default: out += c;
        }
    }
    return out;
}

// The values of a property of a parameter descriptor, comma-separated ("" if it has none), escaped
static std::string propertyValues(const Param::Descriptor& param, const char* name)
{
    Property::Property* prop = param.getProperties().fetchProperty(name);
    std::string values;
    for (int i = 0; prop && i < prop->getDimension(); ++i) {
        values += (i ? "," : "") + prop->getStringValue(i);
    }
    return escaped(values);
}

class DescribeHost : public ImageEffect::Host
{
public:
    // DESCRIBE_HOST_NAME: the host's kOfxPropName (default net.sf.openfx.gmic.describe_plugins), e.g.
    // Natron's, fr.inria.Natron, on which the G'MIC plug-in also registers the old identifiers of
    // renamed filters. DESCRIBE_HOST_IS_NATRON=1: kNatronOfxHostIsNatron is 1, as Natron sets it
    // whatever host name its preferences give it
    DescribeHost()
    {
        const char* const name = std::getenv("DESCRIBE_HOST_NAME");
        _properties.setStringProperty(kOfxPropName, name && *name ? name : "net.sf.openfx.gmic.describe_plugins");
        const char* const isNatron = std::getenv("DESCRIBE_HOST_IS_NATRON");
        if (isNatron && std::string(isNatron) == "1") {
            _properties.setIntProperty(kNatronOfxHostIsNatron, 1);
        }
    }
    // DESCRIBE_NO_OFXSETHOST=1: as an OpenFX 1.4 host, the plug-ins' OfxSetHost (OpenFX 1.5) is not called
    bool supportsOfxSetHost() const override
    {
        const char* const v = std::getenv("DESCRIBE_NO_OFXSETHOST");
        return !(v && std::string(v) == "1");
    }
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
    const int minPlugins = argc > 1 ? std::atoi(argv[1]) : 1;

    // only the bundle under test (OFX_PLUGIN_PATH), not the plug-ins installed in the standard OFX
    // folders, as hostDemo --no-std-paths in the render test
    PluginCache::useStdOFXPluginsLocation(false);
    PluginCache::getPluginCache()->setCacheVersion("gmicDescribePluginsV1");
    DescribeHost host;
    ImageEffect::PluginCache cache(&host);
    cache.registerInCache(*PluginCache::getPluginCache());
    PluginCache::getPluginCache()->scanPluginFiles();

    const std::vector<ImageEffect::ImageEffectPlugin*>& plugins = cache.getPlugins();
    int ok = 0, failed = 0;
    for (size_t i = 0; i < plugins.size(); ++i) {
        const std::string id = plugins[i]->getIdentifier();
        std::fprintf(stderr, "PLUGIN %s\n", id.c_str());
        std::fprintf(stderr, "VERSION %s %d.%d\n", id.c_str(), plugins[i]->getVersionMajor(),
                     plugins[i]->getVersionMinor());
        // the menu group ('/' between nested groups) and the label
        const ImageEffect::Descriptor& desc = plugins[i]->getDescriptor();
        std::fprintf(stderr, "GROUPING %s\t%s\t%s\n", id.c_str(), desc.getPluginGrouping().c_str(), desc.getLabel().c_str());
        if (desc.isObsolete()) {
            std::fprintf(stderr, "OBSOLETE %s\n", id.c_str());
        }
        // Pick the context from what the plug-in advertises (Filter if available, else General),
        // and fail if describing that context fails: getContext() also returns nullptr when the
        // describe actions fail, so falling back to another context would hide a regression.
        const std::set<std::string>& contexts = plugins[i]->getContexts();
        std::string context;
        if (contexts.count(kOfxImageEffectContextFilter)) {
            context = kOfxImageEffectContextFilter;
        } else if (contexts.count(kOfxImageEffectContextGeneral)) {
            context = kOfxImageEffectContextGeneral;
        }
        ImageEffect::Descriptor* d = context.empty() ? nullptr : plugins[i]->getContext(context);
        if (d) {
            ++ok;
            // for render_plugins.py: the context and the input clips, tab-separated
            std::string clips;
            const std::vector<ImageEffect::ClipDescriptor*>& byOrder = d->getClipsByOrder();
            for (size_t c = 0; c < byOrder.size(); ++c) {
                if (byOrder[c]->getName() == kOfxImageEffectOutputClipName) {
                    continue;
                }
                clips += "\t" + byOrder[c]->getName();
            }
            std::fprintf(stderr, "RENDERINFO %s\t%s%s\n", id.c_str(), context.c_str(), clips.c_str());
            // for describe_plugins.sh (PUSH_BUTTON_COUNT): the push buttons, i.e. G'MIC's button()
            // parameters (issue #174)
            const std::list<Param::Descriptor*>& params = d->getParamList();
            for (std::list<Param::Descriptor*>::const_iterator p = params.begin(); p != params.end(); ++p) {
                if ((*p)->getType() == kOfxParamTypePushButton) {
                    std::fprintf(stderr, "PUSHBUTTON %s\t%s\n", id.c_str(), (*p)->getName().c_str());
                }
                // for gmic_develop_report.py: each parameter as the host sees it (type, label,
                // default, range, choice options, secret), tab-separated, each field escaped so
                // that the line stays one line (describe_plugins.sh counts lines that start with
                // PLUGIN, or contain some texts)
                std::string line = "PARAM " + id + "\t" + escaped((*p)->getName()) + "\t" + (*p)->getType() + "\t" +
                                   escaped((*p)->getLabel());
                const char* const props[] = { kOfxParamPropDefault, kOfxParamPropMin, kOfxParamPropMax,
                                              kOfxParamPropChoiceOption, kOfxParamPropSecret };
                for (const char* name : props) {
                    line += std::string("\t") + name + "=" + propertyValues(**p, name);
                }
                std::fprintf(stderr, "%s\n", line.c_str());
            }
        } else {
            ++failed;
            std::printf("DESCRIBE_FAILED %s (context: %s)\n", id.c_str(), context.empty() ? "no Filter or General context" : context.c_str());
        }
    }
    std::printf("plugins=%zu described=%d failed=%d\n", plugins.size(), ok, failed);
    PluginCache::clearPluginCache();

    if (failed > 0 || static_cast<int>(plugins.size()) < minPlugins) {
        std::printf("FAIL: expected at least %d plug-ins and no describe failures\n", minPlugins);
        return 1;
    }
    return 0;
}
