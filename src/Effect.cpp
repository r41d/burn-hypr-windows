#include "Effect.hpp"
#include "LastContent.hpp"

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

using namespace Desktop::View;
using namespace Render::GL;

// Margin around the window. Like on GNOME, it contains the shadow, and some effects fade out
// there (uPadding).
static constexpr int PADDING = 40;

// Glue between Burn My Windows and OpenGL ES. It provides what the GNOME part of common.glsl
// expects. The shader is: GLUE_PRE, common.glsl, <effect>.frag, GLUE_POST.
static const char* GLUE_PRE = R"(
precision highp float;

#define uTexture tex

// On GNOME, the window texture has a transparent margin, so effects which look up pixels
// outside of it get transparent ones. Do the same instead of repeating the outermost pixels.
vec4 bmw_texture2D(sampler2D sampler, vec2 coords) {
    if (coords.x < 0.0 || coords.x > 1.0 || coords.y < 0.0 || coords.y > 1.0)
        return vec4(0.0);
    return texture2D(sampler, coords);
}
#define texture2D bmw_texture2D

varying vec2 v_texcoord;
vec4 cogl_tex_coord_in[1];
vec4 cogl_color_out;
#define main bmw_main
)";

static const char* GLUE_POST = R"(
#undef main
void main() {
    cogl_tex_coord_in[0] = vec4(v_texcoord, 0.0, 1.0);
    bmw_main();
    // Burn My Windows uses straight alpha, Hyprland premultiplied alpha
    gl_FragColor = vec4(cogl_color_out.rgb * cogl_color_out.a, cogl_color_out.a);
}
)";

static const char* VERTEX = R"(
attribute vec2 pos;
varying vec2 v_texcoord;
void main() {
    v_texcoord  = pos;
    gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
}
)";

static std::map<std::string, GLuint> programs;

static std::string                   readShader(const std::string& name) {
    std::ifstream     file(std::string{SHADER_DIR} + "/" + name);
    std::stringstream content;
    if (!file.good())
        LOG(Log::ERR, "[burn-my-windows] Unable to open {}/{}", SHADER_DIR, name);
    else
        content << file.rdbuf();
    return content.str();
}

static GLuint compile(GLenum type, const std::string& source, const std::string& name) {
    const GLuint SHADER = glCreateShader(type);
    const char*  STR    = source.c_str();
    glShaderSource(SHADER, 1, &STR, nullptr);
    glCompileShader(SHADER);

    GLint ok = GL_FALSE;
    glGetShaderiv(SHADER, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE)
        return SHADER;

    std::string log(4096, '\0');
    GLsizei     len = 0;
    glGetShaderInfoLog(SHADER, log.size(), &len, log.data());
    log.resize(len);
    LOG(Log::ERR, "[burn-my-windows] Shader of '{}' failed: {}", name, log);
    glDeleteShader(SHADER);
    return 0;
}

unsigned int effectProgram(const SEffect& effect) {
    const auto [IT, NEW] = programs.try_emplace(effect.name, 0);
    if (!NEW)
        return IT->second;

    const auto COMMON = readShader("common.glsl"), FRAG = readShader(std::string{effect.name} + ".frag");
    if (COMMON.empty() || FRAG.empty())
        return 0;

    const GLuint VERT_SHADER = compile(GL_VERTEX_SHADER, VERTEX, effect.name);
    const GLuint FRAG_SHADER = compile(GL_FRAGMENT_SHADER, GLUE_PRE + COMMON + "\n" + FRAG + GLUE_POST, effect.name);
    if (!VERT_SHADER || !FRAG_SHADER) {
        glDeleteShader(VERT_SHADER);
        glDeleteShader(FRAG_SHADER);
        return 0;
    }

    const GLuint PROGRAM = glCreateProgram();
    glAttachShader(PROGRAM, VERT_SHADER);
    glAttachShader(PROGRAM, FRAG_SHADER);
    glBindAttribLocation(PROGRAM, 0, "pos");
    glLinkProgram(PROGRAM);
    glDeleteShader(VERT_SHADER);
    glDeleteShader(FRAG_SHADER);

    GLint ok = GL_FALSE;
    glGetProgramiv(PROGRAM, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        LOG(Log::ERR, "[burn-my-windows] Unable to link the shader of '{}'", effect.name);
        glDeleteProgram(PROGRAM);
        return 0;
    }

    return IT->second = PROGRAM;
}

void destroyPrograms() {
    if (!Render::GL::g_pHyprOpenGL)
        return;

    Render::GL::g_pHyprOpenGL->makeEGLCurrent();
    for (const auto& [name, program] : programs) {
        glDeleteProgram(program);
    }
    programs.clear();
}

static int windowZIndex(PHLWINDOW window) {
    const auto& WINDOWS = Desktop::windowState()->windows();
    const auto  IT      = std::ranges::find(WINDOWS, window);
    return IT == WINDOWS.end() ? 0 : std::distance(WINDOWS.begin(), IT);
}

static float randomFloat() {
    static std::mt19937                          engine{std::random_device{}()};
    static std::uniform_real_distribution<float> dist{0.F, 1.F};
    return dist(engine);
}

SP<CEffectFadeout> CEffectFadeout::create(PHLWINDOW window, const SEffect& effect, int durationMs) {
    const auto MONITOR = window->m_monitor.lock();
    if (!MONITOR)
        return nullptr;

    // Has the size of the monitor and only contains this window
    SP<Render::IFramebuffer> snapshot;
    {
        LastContent::CRestore restore{window};
        snapshot = g_pHyprRenderer->makeSnapshotFB(window);
    }
    if (!snapshot)
        return nullptr;

    auto       self = SP<CEffectFadeout>(new CEffectFadeout());
    const auto POS  = window->position(GEOMETRIC_CURRENT);
    const auto SIZE = window->size(GEOMETRIC_CURRENT);

    self->m_monitor    = MONITOR;
    self->m_workspace  = window->m_workspace;
    self->m_hasWorkspace = !!window->m_workspace;
    self->m_zIndex     = windowZIndex(window);
    self->m_durationMs = durationMs;
    self->m_source     = {
            .type          = Desktop::eFadeoutSource::WINDOW,
            .workspace     = window->m_workspace,
            .pinned        = window->isFloating() && (window->m_state & WINDOW_STATE_PINNED),
            .noScreenShare = window->m_ruleApplicator->noScreenShare().valueOrDefault(),
    };

    const bool OVER_FULLSCREEN = window->isFloating() && window->shouldRenderOverFullscreen() && Fullscreen::controller()->hasFullscreen(window->m_workspace, true);
    if (window->isFloating())
        self->m_plane = OVER_FULLSCREEN ? Desktop::FADEOUT_PLANE_WINDOW_OVER_FULLSCREEN : Desktop::FADEOUT_PLANE_WINDOW_FLOATING;

    // The snapshot does not contain these, see CWindow::unmapWindow()
    const auto& PRESENTATION = window->presentation();
    self->m_alpha = PRESENTATION.alphaValue(WINDOW_ALPHA_FADE) * PRESENTATION.alphaValue(WINDOW_ALPHA_FULLSCREEN) * PRESENTATION.alphaValue(WINDOW_ALPHA_LAYOUT);

    const int BORDER = window->backend().traits().suggestsNoBorder ? 0 : PRESENTATION.borderSize();
    self->m_box      = CBox{POS, SIZE}.expand(BORDER + PADDING);
    self->m_pixelBox = self->m_box.copy().translate(-MONITOR->m_position).scale(MONITOR->m_scale).round();

    auto& gl = Render::GL::g_pHyprOpenGL;
    gl->makeEGLCurrent();

    self->m_program = effectProgram(effect);
    if (!self->m_program)
        return nullptr;

    self->m_window      = g_pHyprRenderer->createFB("burn-my-windows window");
    self->m_framebuffer = g_pHyprRenderer->createFB("burn-my-windows effect");
    for (const auto& fb : {self->m_window, self->m_framebuffer}) {
        if (!fb->alloc(self->m_pixelBox.w, self->m_pixelBox.h, snapshot->m_drmFormat))
            return nullptr;
        fb->setImageDescription(snapshot->imageDescription());
    }

    // Copy the window with its margin. Parts outside of the monitor stay transparent.
    {
        Render::GL::CFramebufferBindingGuard guard{gl};
        gl->disableScissor();
        gl->bindFramebuffer(GL_DRAW_FRAMEBUFFER, GLFB(self->m_window)->getFBID());
        glClearColor(0.F, 0.F, 0.F, 0.F);
        glClear(GL_COLOR_BUFFER_BIT);

        const CBox VISIBLE = self->m_pixelBox.intersection(CBox{{}, snapshot->m_size});
        const CBox DST     = VISIBLE.copy().translate(-self->m_pixelBox.pos());
        gl->bindFramebuffer(GL_READ_FRAMEBUFFER, GLFB(snapshot)->getFBID());
        glBlitFramebuffer(VISIBLE.x, VISIBLE.y, VISIBLE.x + VISIBLE.w, VISIBLE.y + VISIBLE.h, DST.x, DST.y, DST.x + DST.w, DST.y + DST.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    // The standard uniforms of Burn My Windows, see common.glsl. uProgress has to be the first.
    self->m_uniforms = {
        {"uProgress", 1, {0.F}},
        {"uDuration", 1, {durationMs / 1000.F}},
        {"uSize", 2, {(float)self->m_box.w, (float)self->m_box.h}},
        {"uPadding", 1, {(float)PADDING}},
        {"uForOpening", 1, {0.F}},
        {"uIsFullscreen", 1, {Fullscreen::controller()->isFullscreen(window) ? 1.F : 0.F}},
    };
    for (const auto& u : effect.uniforms) {
        if (!u.name)
            break;
        SUniform uniform{u.name, u.count, u.value};
        if (u.kind == BMW_RANDOM)
            std::ranges::generate(uniform.value, randomFloat);
        self->m_uniforms.emplace_back(std::move(uniform));
    }

    self->m_start = std::chrono::steady_clock::now();
    self->renderFrame();
    self->damage();
    return self;
}

float CEffectFadeout::progress() const {
    const auto ELAPSED = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - m_start).count();
    return std::clamp(ELAPSED / m_durationMs, 0.F, 1.F);
}

void CEffectFadeout::renderFrame() {
    auto& gl = Render::GL::g_pHyprOpenGL;
    gl->makeEGLCurrent();
    m_uniforms[0].value[0] = progress();

    // Hyprland caches parts of the GL state, so everything is restored below
    Render::GL::CFramebufferBindingGuard guard{gl};
    GLint                                program = 0, vao = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    const bool BLEND = gl->blendEnabled();

    gl->disableScissor();
    gl->blend(false);
    m_framebuffer->bind();

    gl->setActiveTexture(GL_TEXTURE0);
    m_window->getTexture()->bind();
    glUseProgram(m_program);
    glUniform1i(glGetUniformLocation(m_program, "tex"), 0);
    for (const auto& u : m_uniforms) {
        const GLint LOCATION = glGetUniformLocation(m_program, u.name.c_str());
        switch (u.count) {
            case 1: glUniform1fv(LOCATION, 1, u.value.data()); break;
            case 2: glUniform2fv(LOCATION, 1, u.value.data()); break;
            case 3: glUniform3fv(LOCATION, 1, u.value.data()); break;
            case 4: glUniform4fv(LOCATION, 1, u.value.data()); break;
            default: break;
        }
    }

    static constexpr GLfloat QUAD[] = {0.F, 0.F, 1.F, 0.F, 0.F, 1.F, 1.F, 1.F};
    GLuint                   quadVAO = 0, quadVBO = 0;
    glGenVertexArrays(1, &quadVAO);
    glBindVertexArray(quadVAO);
    glGenBuffers(1, &quadVBO);
    gl->bindArrayBuffer(quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(QUAD), QUAD, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glBindVertexArray(vao);
    gl->bindArrayBuffer(0);
    glDeleteBuffers(1, &quadVBO);
    glDeleteVertexArrays(1, &quadVAO);
    m_window->getTexture()->unbind();
    glUseProgram(program);
    gl->blend(BLEND);
}

void CEffectFadeout::damage() const {
    g_pHyprRenderer->damageBox(m_box);
}

PHLMONITORREF CEffectFadeout::monitor() const {
    return m_monitor;
}

Desktop::eFadeoutPlane CEffectFadeout::plane() const {
    return m_plane;
}

int CEffectFadeout::zIndex() const {
    return m_zIndex;
}

CBox CEffectFadeout::renderBox() const {
    return m_pixelBox;
}

float CEffectFadeout::alpha() const {
    return m_alpha;
}

bool CEffectFadeout::done() const {
    // Hyprland removes empty workspaces when leaving them, and draws fadeouts without a
    // workspace on all of them
    return progress() >= 1.F || (m_hasWorkspace && m_workspace.expired());
}

Vector2D CEffectFadeout::position(eGeometricValueType) const {
    return m_box.pos();
}

Vector2D CEffectFadeout::size(eGeometricValueType) const {
    return m_box.size();
}

CBox CEffectFadeout::geometricBox(eGeometricValueType) const {
    return m_box;
}
