// SPDX-License-Identifier: GPL-3.0-only
// Crafty Synth's plugin window (CraftyEditor.h). Copyright (C) 2026 Jamie (TwistedGenetics).
#include "CraftyEditor.h"
#include "BinaryData.h"

namespace {
const char *mimeOf(const juce::String &path)
{
    if (path.endsWith(".html")) return "text/html";
    if (path.endsWith(".js") || path.endsWith(".mjs")) return "text/javascript";
    if (path.endsWith(".css")) return "text/css";
    if (path.endsWith(".wasm")) return "application/wasm";
    if (path.endsWith(".png")) return "image/png";
    if (path.endsWith(".svg")) return "image/svg+xml";
    if (path.endsWith(".json")) return "application/json";
    return "application/octet-stream";
}

// the web editor's files, as built into the plugin (juce_add_binary_data keeps their file names)
std::optional<juce::WebBrowserComponent::Resource> resource(const juce::String &url)
{
    auto path = url.upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("#", false, false);
    path = path.trimCharactersAtStart("/");
    if (path.isEmpty())
        path = "index.html";
    for (int i = 0; i < BinaryData::namedResourceListSize; i++) {
        const char *name = BinaryData::namedResourceList[i];
        if (path == BinaryData::getNamedResourceOriginalFilename(name)) {
            int size = 0;
            const char *d = BinaryData::getNamedResource(name, size);
            std::vector<std::byte> bytes((size_t)size);
            std::memcpy(bytes.data(), d, (size_t)size);
            return juce::WebBrowserComponent::Resource{std::move(bytes), mimeOf(path)};
        }
    }
    return std::nullopt;
}
} // namespace

CraftyEditor::CraftyEditor(CraftyProcessor &p)
    : AudioProcessorEditor(p), proc(p),
      web(juce::WebBrowserComponent::Options{}
              .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
              .withWinWebView2Options(juce::WebBrowserComponent::Options::WinWebView2{}.withUserDataFolder(
                  juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("CraftySynthWebView")))
              .withNativeIntegrationEnabled()
              .withKeepPageLoadedWhenBrowserIsHidden()
              .withResourceProvider(resource)
              .withEventListener("crafty-resize", [this](const juce::var &v) {   // the page's corner handle
                  if (auto *o = v.getDynamicObject()) {
                      auto *c = getConstrainer();
                      const int w = juce::jlimit(c->getMinimumWidth(), c->getMaximumWidth(), (int)o->getProperty("w"));
                      const int h = juce::jlimit(c->getMinimumHeight(), c->getMaximumHeight(), (int)o->getProperty("h"));
                      if (w != getWidth() || h != getHeight())
                          setSize(w, h);
                  }
              })
              .withEventListener("crafty-aspect", [this](const juce::var &v) {   // 0.28: the synth's shape (w / h)
                  if (auto *o = v.getDynamicObject()) {
                      const double w = o->getProperty("w"), h = o->getProperty("h");
                      if (w > 0.0 && h > 0.0) {
                          proc.layoutAspect = w / h;
                          getConstrainer()->setFixedAspectRatio(w / h);   // the host's edges keep it too
                      }
                  }
              })
              .withEventListener("crafty-program", [this](const juce::var &v) {  // 0.28: a preset from the page
                  if (auto *o = v.getDynamicObject()) {
                      const int n = o->getProperty("n");
                      if (n < 0)
                          proc.tellProgram();     // (the page asks which)
                      else
                          proc.setCurrentProgram(n);
                  }
              })
              .withEventListener("crafty-tables", [this](const juce::var &v) { proc.tablesFromEditor(v); })
              .withEventListener("crafty-midi", [this](const juce::var &v) {
                  std::vector<uint8_t> f;
                  if (auto *a = v.getArray())
                      for (auto &x : *a)
                          f.push_back((uint8_t)(int)x);
                  proc.fromEditor(f);
              }))
{
    addAndMakeVisible(web);
    proc.toEditor = [this](const std::vector<uint8_t> &f) {
        juce::Array<juce::var> a;
        for (auto b : f)
            a.add((int)b);
        web.emitEventIfBrowserIsVisible("crafty-midi", juce::var(a));
    };
    proc.toEditorTables = [this](const juce::var &v) { web.emitEventIfBrowserIsVisible("crafty-tables", v); };
    proc.toEditorProgram = [this](int n) {
        auto *o = new juce::DynamicObject();
        o->setProperty("n", n);
        web.emitEventIfBrowserIsVisible("crafty-program", juce::var(o));
    };
    // resizable by the host's window edges, and by the page's own corner handle ("crafty-resize"): JUCE's corner
    // component would sit under the web view, where it can't be reached
    setResizable(true, false);
    setResizeLimits(600, 240, 4000, 3000);
    if (proc.layoutAspect > 1.0)                    // the shape the page last reported (it tells it again on load)
        getConstrainer()->setFixedAspectRatio(proc.layoutAspect);
    setSize(proc.editorW, proc.editorH);
    web.goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
}

CraftyEditor::~CraftyEditor()
{
    proc.toEditor = nullptr;
    proc.toEditorTables = nullptr;
    proc.toEditorProgram = nullptr;
}

void CraftyEditor::resized()
{
    web.setBounds(getLocalBounds());
    proc.editorW = getWidth();
    proc.editorH = getHeight();
}
