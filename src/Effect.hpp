#pragma once

#include <hyprland/src/desktop/state/Fadeout.hpp>
#include <hyprland/src/render/Framebuffer.hpp>

#include <chrono>
#include <string>
#include <vector>

#include "settings.hpp"

struct SUniform {
    std::string          name;
    int                  count = 0;
    std::array<float, 4> value = {};
};

// The program of an effect: Burn My Windows' common.glsl and <effect>.frag with some glue.
// Returns 0 on failure. The programs are cached.
unsigned int effectProgram(const SEffect& effect);
void         destroyPrograms();

// A closing window which is drawn with an effect. Hyprland draws framebuffer() at the right
// place between the other windows, and removes this when it is done.
class CEffectFadeout : public Desktop::IFadeout {
  public:
    // Null if the window can't be drawn, e.g. because it is on a hidden workspace.
    static SP<CEffectFadeout>      create(PHLWINDOW window, const SEffect& effect, int durationMs);

    PHLMONITORREF                  monitor() const override;
    Desktop::eFadeoutPlane         plane() const override;
    int                            zIndex() const override;
    CBox                           renderBox() const override;
    float                          alpha() const override;
    bool                           done() const override;

    Vector2D                       position(eGeometricValueType) const override;
    Vector2D                       size(eGeometricValueType) const override;
    CBox                           geometricBox(eGeometricValueType) const override;

    // Draws the current frame of the effect to framebuffer().
    void                           renderFrame();
    void                           damage() const;

  private:
    CEffectFadeout() = default;

    float                                 progress() const;

    PHLMONITORREF                         m_monitor;
    Desktop::eFadeoutPlane                m_plane  = Desktop::FADEOUT_PLANE_WINDOW_TILED;
    int                                   m_zIndex = 0;
    float                                 m_alpha  = 1.F;
    bool                                  m_hasWorkspace = false;
    CBox                                  m_box;     // window with margin, layout coordinates
    CBox                                  m_pixelBox; // the same in pixels on the monitor
    SP<Render::IFramebuffer>              m_window;  // the window with margin
    unsigned int                          m_program = 0;
    std::vector<SUniform>                 m_uniforms;
    std::chrono::steady_clock::time_point m_start;
    int                                   m_durationMs = 0;
};
