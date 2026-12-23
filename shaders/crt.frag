// Old TV power-off, like Noctalia's "crt" lock screen transition: the window
// squashes into a glowing line, the line pinches into a dot, the dot fades out.
//
// Ported from crt_color() in Noctalia's lockscreen_transition_program.cpp
// (https://github.com/noctalia-dev/noctalia).
// SPDX-FileCopyrightText: 2026 Noctalia Authors
// SPDX-License-Identifier: MIT
//
// Differences: Noctalia's sizes are relative to the screen height. Here they are
// in pixels (as on a 1080 px high screen), so the line and its glow look the same
// for small windows. The edge is sharp at the start, as a window has visible edges.
//
// Uses the interface of Burn My Windows' common.glsl, like its own effects.

const float THICKNESS = 4.32;   // of the line and the dot
const float EDGE      = 3.42;   // softness of the edge
const float GLOW      = 0.0833; // falloff of the glow, per pixel

void main() {
  // Noctalia uses the same easing for its lock transition
  float progress = easeInOutCubic(uForOpening ? 1.0 - uProgress : uProgress);

  float squash  = smoothstep(0.0, 0.55, progress);
  float pinch   = smoothstep(0.5, 0.85, progress);
  float whiten  = smoothstep(0.2, 0.55, progress);
  float dotFade = 1.0 - smoothstep(0.85, 1.0, progress);

  // The window without the margin, and the position relative to its center
  vec2 window = uSize - 2.0 * uPadding;
  vec2 p      = (iTexCoord.st - 0.5) * uSize;

  vec2 size = vec2(max(window.x * (1.0 - pinch), THICKNESS),
                   mix(window.y, THICKNESS, squash));

  // Distance to the squashed window. Its corners only get round during the pinch, so
  // that the final dot is circular.
  float corner = 0.5 * min(size.x, size.y) * pinch;
  vec2 q       = abs(p) - 0.5 * size + corner;
  float dist   = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
  float edge   = mix(0.5, EDGE, squash);
  float mask   = 1.0 - smoothstep(-edge, edge, dist);

  // Stay half a pixel inside of the window to not blend with the margin around it
  vec2 limit   = 0.5 * window - 0.5;
  vec2 source  = p / size * window;
  vec4 texel   = getInputColor(clamp(source, -limit, limit) / uSize + 0.5);
  vec3 color   = mix(texel.rgb, vec3(1.0), whiten);
  float content = mask * dotFade * texel.a;

  // Fades out at the end of the drawable area
  vec2 border = 0.5 * uSize - abs(p);
  float glow  = exp(-max(dist, 0.0) * GLOW) * whiten * dotFade * 0.6;
  glow *= smoothstep(0.0, 20.0, min(border.x, border.y));

  float alpha = clamp(content + glow, 0.0, 1.0);
  vec3 rgb    = min(color * content + vec3(glow), vec3(alpha));
  vec4 oColor = vec4(alpha > 0.0 ? rgb / alpha : vec3(0.0), alpha);

  // The shadow in the margin is squashed with the window and fades out
  vec4 shadow = getInputColor(source / uSize + 0.5);
  shadow.a *= (1.0 - mask) * (1.0 - whiten);

  setOutputColor(alphaOver(shadow, oColor));
}
