#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/config/values/types/BoolValue.hpp>
#include <hyprland/src/config/values/types/FloatValue.hpp>
#include <hyprland/src/config/values/types/IntValue.hpp>
#include <hyprland/src/config/values/types/StringValue.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

#include <algorithm>
#include <map>
#include <random>
#include <sstream>

#include "Effect.hpp"
#include "LastContent.hpp"

static constexpr int MIN_DURATION_MS = 50;
static constexpr int MAX_DURATION_MS = 10000;

static HANDLE        PHANDLE = nullptr;

static struct {
    SP<Config::Values::CStringValue> effect, effectFloating;
    SP<Config::Values::CIntValue>    duration, durationFloating;

    // The settings of the effects, see settings.hpp
    std::map<std::string, SP<Config::Values::CFloatValue>> numbers;
    std::map<std::string, SP<Config::Values::CBoolValue>>  switches;
} config;

static std::vector<WP<CEffectFadeout>> fadeouts;
static wl_event_source*                timer = nullptr;

// Everything Hyprland could call has to be gone before the plugin is unloaded
static struct {
    CHyprSignalListener       open, close, render;
    UP<SEventLoopDoLaterLock> restoreRules;
} listeners;

// Windows with the temporary no_anim rule, see startEffect()
static std::vector<PHLWINDOWREF> noAnimWindows;

static void                      restoreRules() {
    for (const auto& w : noAnimWindows) {
        if (const auto WINDOW = w.lock(); WINDOW)
            WINDOW->m_ruleApplicator->noAnim().unset(Desktop::Types::PRIORITY_SET_PROP);
    }
    noAnimWindows.clear();
}

static const SEffect*                  findEffect(const std::string& name) {
    const auto IT = std::ranges::find_if(EFFECTS, [&](const auto& e) { return name == e.name; });
    return IT == std::ranges::end(EFFECTS) ? nullptr : &*IT;
}

static std::vector<std::string> splitNames(std::string names) {
    std::ranges::replace(names, ',', ' ');
    std::istringstream       stream(names);
    std::vector<std::string> result;
    for (std::string name; stream >> name;) {
        result.emplace_back(name);
    }
    return result;
}

// Picks a random one of the effects in the setting, null for no effect
static const SEffect* pickEffect(bool floating) {
    // An empty string is stored as STRVAL_EMPTY
    const auto  FLOATING = config.effectFloating->value();
    const auto  NAMES    = splitNames(floating && !FLOATING.empty() && FLOATING != STRVAL_EMPTY ? FLOATING : config.effect->value());
    if (NAMES.empty())
        return nullptr;

    static auto engine = std::mt19937{std::random_device{}()};
    const auto  RANDOM = [](size_t size) { return std::uniform_int_distribution<size_t>{0, size - 1}(engine); };

    const auto& NAME = NAMES[RANDOM(NAMES.size())];
    return NAME == "random" ? &EFFECTS[RANDOM(std::size(EFFECTS))] : findEffect(NAME);
}

// The effect with the values of the config
static SEffect configuredEffect(SEffect effect) {
    for (auto& u : effect.uniforms) {
        if (u.kind == BMW_NUMBER)
            u.value[0] = config.numbers.at(u.option)->value();
        else if (u.kind == BMW_SWITCH)
            u.value[0] = config.switches.at(u.option)->value() ? 1.F : 0.F;
    }
    return effect;
}

static int pickDuration(const SEffect& effect, bool floating) {
    if (floating && config.durationFloating->value() > 0)
        return std::max<int>(config.durationFloating->value(), MIN_DURATION_MS);
    if (config.duration->value() > 0)
        return std::max<int>(config.duration->value(), MIN_DURATION_MS);
    return effect.durationMs;
}

static std::expected<void, std::string> validateEffects(const std::string& names) {
    if (names == STRVAL_EMPTY)
        return {};

    for (const auto& name : splitNames(names)) {
        if (name == "none" || name == "random" || findEffect(name))
            continue;

        std::string available;
        for (const auto& e : EFFECTS) {
            available += std::string{" "} + e.name;
        }
        return std::unexpected("unknown effect '" + name + "', use none, random or one of:" + available);
    }
    return {};
}

static int onTick(void*) {
    std::erase_if(fadeouts, [](const auto& f) { return f.expired(); });
    if (fadeouts.empty())
        return 0;

    float refresh = 60.F;
    for (const auto& f : fadeouts) {
        const auto FADEOUT = f.lock();
        FADEOUT->damage();
        if (const auto MONITOR = FADEOUT->monitor().lock(); MONITOR)
            refresh = std::max(refresh, MONITOR->m_refreshRate);
    }
    wl_event_source_timer_update(timer, std::max(1, (int)(1000.F / refresh)));
    return 0;
}

static void startEffect(PHLWINDOW window) {
    static auto PANIMENABLED = CConfigValue<Config::INTEGER>("animations:enabled");
    auto&       noAnim       = window->m_ruleApplicator->noAnim();
    if (!*PANIMENABLED || noAnim.valueOrDefault())
        return;

    const bool  FLOATING = window->isFloating();
    const auto* EFFECT   = pickEffect(FLOATING);
    if (!EFFECT)
        return;

    const auto FADEOUT = CEffectFadeout::create(window, configuredEffect(*EFFECT), pickDuration(*EFFECT, FLOATING));
    if (!FADEOUT)
        return;

    // Hyprland skips its own animation for windows with this rule. It is only checked while
    // the window is unmapped, right after this event. The window may be opened again later.
    noAnim.set(true, Desktop::Types::PRIORITY_SET_PROP);
    noAnimWindows.emplace_back(window);
    listeners.restoreRules = g_pEventLoopManager->doLaterLock(restoreRules);

    Desktop::fadingOutState()->add(FADEOUT);
    fadeouts.emplace_back(FADEOUT);
    wl_event_source_timer_update(timer, 1);
}

static void onClose(PHLWINDOW window) {
    startEffect(window);
    LastContent::forget(window);
}

static void onRender(PHLMONITOR monitor) {
    for (const auto& f : fadeouts) {
        if (const auto FADEOUT = f.lock(); FADEOUT && FADEOUT->monitor() == monitor && !FADEOUT->done())
            FADEOUT->renderFrame();
    }
}

// Do NOT change this function.
APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;

    const std::string HASH        = __hyprland_api_get_hash();
    const std::string CLIENT_HASH = __hyprland_api_get_client_hash();
    if (HASH != CLIENT_HASH) {
        HyprlandAPI::addNotification(PHANDLE, "[burn-my-windows] Built for a different version of Hyprland", CHyprColor{1.0, 0.2, 0.2, 1.0}, 5000);
        throw std::runtime_error("[burn-my-windows] Version mismatch");
    }

    using namespace Config::Values;
    config.effect           = makeShared<CStringValue>("plugin:burn_my_windows:close_effect", "Effect for closing windows: a name, random, none, or a list to pick a random one from", "fire",
                                             SStringValueOptions{.validator = validateEffects});
    config.effectFloating   = makeShared<CStringValue>("plugin:burn_my_windows:close_effect_floating", "The same for floating windows. Uses close_effect if empty", "",
                                                     SStringValueOptions{.validator = validateEffects});
    config.duration         = makeShared<CIntValue>("plugin:burn_my_windows:close_duration", "Duration in ms, 0 for the default of the effect", 0,
                                            SIntValueOptions{.min = 0, .max = MAX_DURATION_MS});
    config.durationFloating = makeShared<CIntValue>("plugin:burn_my_windows:close_duration_floating", "The same for floating windows. Uses close_duration if 0", 0,
                                                    SIntValueOptions{.min = 0, .max = MAX_DURATION_MS});
    HyprlandAPI::addConfigValueV2(PHANDLE, config.effect);
    HyprlandAPI::addConfigValueV2(PHANDLE, config.effectFloating);
    HyprlandAPI::addConfigValueV2(PHANDLE, config.duration);
    HyprlandAPI::addConfigValueV2(PHANDLE, config.durationFloating);
    for (const auto& e : EFFECTS) {
        for (const auto& u : e.uniforms) {
            if (u.kind == BMW_NUMBER) {
                const auto VALUE = makeShared<CFloatValue>(u.option, "Setting of a Burn My Windows effect", u.value[0], SFloatValueOptions{.min = u.min, .max = u.max});
                HyprlandAPI::addConfigValueV2(PHANDLE, VALUE);
                config.numbers.emplace(u.option, VALUE);
            } else if (u.kind == BMW_SWITCH) {
                const auto VALUE = makeShared<CBoolValue>(u.option, "Setting of a Burn My Windows effect", u.value[0] != 0.F);
                HyprlandAPI::addConfigValueV2(PHANDLE, VALUE);
                config.switches.emplace(u.option, VALUE);
            }
        }
    }
    HyprlandAPI::reloadConfig();

    timer = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, onTick, nullptr);

    for (const auto& w : Desktop::windowState()->windows()) {
        if (w->mapped())
            LastContent::track(w);
    }

    listeners.open   = Event::bus()->m_events.window.open.listen([](PHLWINDOW w) { LastContent::track(w); });
    listeners.close  = Event::bus()->m_events.window.close.listen([](PHLWINDOW w) { onClose(w); });
    listeners.render = Event::bus()->m_events.render.pre.listen([](PHLMONITOR m) { onRender(m); });

    return {"burn-my-windows", "Close windows with the effects of Burn My Windows", "Lennart Buhl", "0.1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    listeners = {};
    restoreRules();

    // The code of running effects is about to be unloaded
    std::erase_if(fadeouts, [](const auto& f) { return f.expired(); });
    for (const auto& f : fadeouts) {
        f->damage();
    }
    if (!fadeouts.empty())
        Desktop::fadingOutState()->clear();
    fadeouts.clear();
    LastContent::clear();

    if (timer)
        wl_event_source_remove(timer);
    timer = nullptr;
    destroyPrograms();
    config = {};
}
