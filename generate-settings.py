#!/usr/bin/env python3
"""Generates src/settings.hpp.

Hyprland has no settings dialog for the Burn My Windows effects, so the plugin has a
table with the default settings of each effect. Numbers and switches can be changed in the
Hyprland config. Run this when changing the pinned Burn My Windows commit in default.nix:

  ./generate-settings.py <burn-my-windows> > src/settings.hpp

To add an effect, look up in its src/effects/*.js which setting goes to which uniform,
and add it to EFFECTS. It must not have an actor scale other than 1.0, textures, layers
or use the pointer.

Fails if the settings do not match the uniforms of the shaders any more.
"""
import re
import sys
import xml.etree.ElementTree as ET

SCHEMA = "schemas/org.gnome.shell.extensions.burn-my-windows-profile.gschema.xml"
MAX_UNIFORMS = 20  # with the terminator

# Our own durations in ms, instead of the default of the effect
DURATIONS = {"fire": 1000}

# Effects which are not from Burn My Windows (shaders/): name -> duration in ms
OWN_EFFECTS = {"crt": 500}


def value(uniform, key):  # a number or a switch
    return uniform, "value", key, 1


def color(uniform, key, count=4):  # RGBA, or RGB with count=3
    return uniform, "color", key, count


def rand(uniform, count):  # random for each animation
    return uniform, "random", None, count


# Name (= shader file and settings prefix) -> uniforms
EFFECTS = {
    "aura-glow": [
        value("uSpeed", "aura-glow-speed"),
        value("uRandomColor", "aura-glow-random-color"),
        value("uStartHue", "aura-glow-start-hue"),
        value("uSaturation", "aura-glow-saturation"),
        value("uEdgeSize", "aura-glow-edge-size"),
        value("uEdgeHardness", "aura-glow-edge-hardness"),
        value("uBlur", "aura-glow-blur"),
        rand("uSeed", 2),
    ],
    "energize-a": [
        color("uColor", "energize-a-color", 3),
        value("uScale", "energize-a-scale"),
    ],
    "energize-b": [
        color("uColor", "energize-b-color", 3),
        value("uScale", "energize-b-scale"),
    ],
    "fire": [
        *(color(f"uGradient{i}", f"fire-color-{i}") for i in range(1, 6)),
        value("u3DNoise", "fire-3d-noise"),
        value("uRandomColor", "fire-random-color"),
        rand("uSeed", 1),
        value("uScale", "fire-scale"),
        value("uMovementSpeed", "fire-movement-speed"),
        value("uClosingBottomToTop", "fire-closing-bottom-to-top"),
        value("uOpeningBottomToTop", "fire-opening-bottom-to-top"),
    ],
    "focus": [
        value("uBlurAmount", "focus-blur-amount"),
        value("uBlurQuality", "focus-blur-quality"),
    ],
    "glide": [
        value("uScale", "glide-scale"),
        value("uSquish", "glide-squish"),
        value("uTilt", "glide-tilt"),
        value("uShift", "glide-shift"),
    ],
    "glitch": [
        rand("uSeed", 1),
        color("uColor", "glitch-color"),
        value("uScale", "glitch-scale"),
        value("uStrength", "glitch-strength"),
        value("uSpeed", "glitch-speed"),
    ],
    "hexagon": [
        value("uAdditiveBlending", "hexagon-additive-blending"),
        rand("uSeed", 2),
        value("uScale", "hexagon-scale"),
        value("uLineWidth", "hexagon-line-width"),
        color("uGlowColor", "hexagon-glow-color"),
        color("uLineColor", "hexagon-line-color"),
    ],
    # Uses GNOME's accent color by default, and this color if there is none
    "materialize": [
        color("uColor", "materialize-color"),
        value("uStartScale", "materialize-start-scale"),
        value("uSteps", "materialize-steps"),
    ],
    "mushroom": [
        *(color(f"uStarColor{i}", f"mushroom-star-color-{i}") for i in range(6)),
        value("uScaleStyle", "mushroom-scale-style"),
        value("uSparkCount", "mushroom-spark-count"),
        color("uSparkColor", "mushroom-spark-color"),
        value("uSparkRotation", "mushroom-spark-rotation"),
        color("uRaysColor", "mushroom-rays-color"),
        value("uRingCount", "mushroom-ring-count"),
        value("uRingRotation", "mushroom-ring-rotation"),
        value("uStarCount", "mushroom-star-count"),
        rand("uSeed", 2),
    ],
    "pixel-wheel": [
        value("uPixelSize", "pixel-wheel-pixel-size"),
        value("uSpokeCount", "pixel-wheel-spoke-count"),
    ],
    "pixelate": [
        value("uNoise", "pixelate-noise"),
        value("uPixelSize", "pixelate-pixel-size"),
    ],
    "portal": [
        rand("uSeed", 2),
        color("uColor", "portal-color", 3),
        value("uDetails", "portal-details"),
        value("uRotationSpeed", "portal-rotation-speed"),
        value("uWhirling", "portal-whirling"),
    ],
    "rgbwarp": [
        value("uBrightness", "rgbwarp-brightness"),
        value("uSpeedR", "rgbwarp-speed-r"),
        value("uSpeedG", "rgbwarp-speed-g"),
        value("uSpeedB", "rgbwarp-speed-b"),
    ],
    "team-rocket": [
        value("uAnimationSplit", "team-rocket-animation-split"),
        value("uHorizontalSparklePosition", "team-rocket-horizontal-sparkle-position"),
        value("uVerticalSparklePosition", "team-rocket-vertical-sparkle-position"),
        value("uWindowRotation", "team-rocket-window-rotation"),
        value("uSparkleRot", "team-rocket-sparkle-rot"),
        value("uSparkleSize", "team-rocket-sparkle-size"),
        rand("uSeed", 2),
    ],
    "tv": [
        color("uColor", "tv-effect-color"),
        value("uScaling", "tv-scaling"),
        value("uGlowingLine", "tv-glowing-line"),
    ],
    "tv-glitch": [
        rand("uSeed", 1),
        color("uColor", "tv-glitch-color"),
        value("uScale", "tv-glitch-scale"),
        value("uStrength", "tv-glitch-strength"),
        value("uSpeed", "tv-glitch-speed"),
    ],
    "venetian-blinds": [
        value("uSlats", "venetian-blinds-slats"),
        value("uDelay", "venetian-blinds-delay"),
        value("uPerspective", "venetian-blinds-perspective"),
        value("uPullUp", "venetian-blinds-pull-up"),
    ],
    "wisps": [
        rand("uSeed", 2),
        value("uScale", "wisps-scale"),
        *(color(f"uColor{i}", f"wisps-color-{i}", 3) for i in range(1, 4)),
    ],
}

HEADER = """\
// Generated by generate-settings.py, do not edit
#pragma once

#include <array>

// Burn My Windows (https://github.com/Schneegans/Burn-My-Windows) effects which work as
// close effects: the uniforms and default durations, taken from the effects' default
// settings. Not included: effects which draw outside of the window, load extra images,
// draw behind the window or follow the pointer.
//
// Effects without uniforms are not from Burn My Windows, see shaders/.

enum eUniformKind {
    BMW_COLOR,  // can not be changed in the config
    BMW_RANDOM, // random values in [0..1), new for each animation
    BMW_NUMBER,
    BMW_SWITCH,
};

struct SEffectUniform {
    const char*          name  = nullptr;
    eUniformKind         kind  = BMW_COLOR;
    int                  count = 0;
    std::array<float, 4> value = {};

    // Only for numbers and switches: the config option, and the range of numbers
    const char* option = nullptr;
    float       min = 0.F, max = 0.F;
};

struct SEffect {
    const char*                                 name; // also the name of the shader file
    int                                         durationMs;
    std::array<SEffectUniform, %d> uniforms; // terminated by a null name
};

inline const SEffect EFFECTS[] = {""" % MAX_UNIFORMS

FOOTER = "};"


def parse_number(key, setting):
    kind, text = setting
    if kind == "b":
        return [1.0 if text == "true" else 0.0]
    if kind in ("d", "i"):
        return [float(text)]
    sys.exit(f"{key}: not a number or a switch")


def parse_color(key, setting, count):
    text = setting[1].strip('"')
    match = re.fullmatch(r"rgba?\(([^)]*)\)", text)
    if not match:
        sys.exit(f"{key}: unknown color format '{text}'")
    parts = [float(part) for part in match.group(1).split(",")]
    alpha = parts[3] if len(parts) == 4 else 1.0
    return [*(part / 255 for part in parts[:3]), alpha][:count]


def parse_ranges(repo, name):  # from the sliders in the settings dialog
    ranges = {}
    for item in ET.parse(f"{repo}/resources/ui/adw/{name}.ui").iter("object"):
        if item.get("class") == "GtkAdjustment":
            props = {prop.get("name"): prop.text for prop in item.iter("property")}
            ranges[item.get("id")] = float(props.get("lower", 0)), float(props["upper"])
    return ranges


def number(value):
    return f"{float(f'{value:.6g}')!r}f"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    repo = sys.argv[1]
    settings = {
        key.get("name"): (key.get("type"), key.find("default").text.strip())
        for key in ET.parse(f"{repo}/{SCHEMA}").iter("key")
    }

    table = {name: (duration, []) for name, duration in OWN_EFFECTS.items()}
    for name, uniforms in EFFECTS.items():
        with open(f"{repo}/resources/shaders/{name}.frag", encoding="utf-8") as file:
            shader = file.read()
        declared = set(re.findall(r"^uniform\s+\w+\s+(\w+)\s*;", shader, re.MULTILINE))
        known = {uniform[0] for uniform in uniforms}
        if declared != known:
            sys.exit(f"{name}: the uniforms changed: {sorted(declared ^ known)}")
        if len(uniforms) >= MAX_UNIFORMS:
            sys.exit(f"{name}: too many uniforms")

        ranges = parse_ranges(repo, name)
        rows = []
        for uniform, kind, key, count in uniforms:
            if kind == "random":
                rows.append(f'{{"{uniform}", BMW_RANDOM, {count}, {{}}}},')
                continue
            if kind == "color":
                numbers = ", ".join(map(number, parse_color(key, settings[key], count)))
                rows.append(f'{{"{uniform}", BMW_COLOR, {count}, {{{numbers}}}}},')
                continue
            default = number(parse_number(key, settings[key])[0])
            option = f'"plugin:burn_my_windows:{key.replace("-", "_")}"'
            if settings[key][0] == "b":
                rows.append(f'{{"{uniform}", BMW_SWITCH, 1, {{{default}}}, {option}}},')
            else:
                limits = ", ".join(map(number, ranges[key]))
                rows.append(f'{{"{uniform}", BMW_NUMBER, 1, {{{default}}}, {option}, {limits}}},')
        duration = DURATIONS.get(name, int(settings[f"{name}-animation-time"][1]))
        table[name] = (duration, rows)

    print(HEADER)
    for name, (duration, rows) in sorted(table.items()):
        print(f'    {{"{name}", {duration}, {{{{')
        for row in rows:
            print(f"        {row}")
        print("    }}},")
    print(FOOTER)


main()
