#include "LastContent.hpp"

#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/helpers/signal/Signal.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Texture.hpp>

#include <map>

struct SContent {
    SP<Render::ITexture> texture;
    Vector2D             size, bufferSize;
    CHyprSignalListener  commit;
};

static std::map<PHLWINDOWREF, SContent> contents;

static SP<CWLSurfaceResource>           surfaceOf(PHLWINDOW window) {
    const auto SURFACE = window ? window->wlSurface() : nullptr;
    return SURFACE ? SURFACE->resource() : nullptr;
}

void LastContent::track(PHLWINDOW window) {
    const auto SURFACE = surfaceOf(window);
    if (!SURFACE)
        return;

    auto& content = contents[window];
    auto  save    = [&content, weak = WP<CWLSurfaceResource>{SURFACE}] {
        const auto SURFACE = weak.lock();
        if (!SURFACE || !SURFACE->m_current.texture)
            return;
        content.texture    = SURFACE->m_current.texture;
        content.size       = SURFACE->m_current.size;
        content.bufferSize = SURFACE->m_current.bufferSize;
    };
    save();
    content.commit = SURFACE->m_events.commit.listen(save);
}

void LastContent::forget(PHLWINDOW window) {
    contents.erase(window);
}

void LastContent::clear() {
    contents.clear();
}

LastContent::CRestore::CRestore(PHLWINDOW window) {
    const auto SURFACE = surfaceOf(window);
    const auto IT      = contents.find(window);
    if (!SURFACE || SURFACE->m_current.texture || IT == contents.end() || !IT->second.texture)
        return;

    m_window                      = window;
    SURFACE->m_current.texture    = IT->second.texture;
    SURFACE->m_current.size       = IT->second.size;
    SURFACE->m_current.bufferSize = IT->second.bufferSize;
}

LastContent::CRestore::~CRestore() {
    const auto SURFACE = surfaceOf(m_window.lock());
    if (!SURFACE)
        return;

    SURFACE->m_current.texture.reset();
    SURFACE->m_current.size       = {};
    SURFACE->m_current.bufferSize = {};
}
