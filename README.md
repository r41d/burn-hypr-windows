# burn-hypr-windows

A Hyprland plugin which closes windows with the effects of
[Burn My Windows](https://github.com/Schneegans/Burn-My-Windows). It uses the original
shaders of the GNOME extension.

**Prototype.** Made for Hyprland 0.57.2. Only tested with software rendering so far, not on
a real GPU.

## Effects

aura-glow, crt, energize-a, energize-b, fire, focus, glide, glitch, hexagon, materialize,
mushroom, pixel-wheel, pixelate, portal, rgbwarp, team-rocket, tv, tv-glitch,
venetian-blinds, wisps

`crt` is not from Burn My Windows but from the lock screen of
[Noctalia](https://github.com/noctalia-dev/noctalia).

## Install (Nix)

Build it with the same nixpkgs as Hyprland:

```nix
pkgs.callPackage (builtins.fetchGit {
  url = "https://github.com/r41d/burn-hypr-windows";
  rev = "..."; # a commit of this repository
}) { }
```

and load `lib/libburn-my-windows.so` of the package:

```lua
hl.plugin.load("/nix/store/.../lib/libburn-my-windows.so")
```

To try it out: `hyprctl plugin load <path>`.

## Settings

```lua
hl.config({
    plugin = {
        burn_my_windows = {
            close_effect = "crt tv glide",  -- an effect, "random", "none", or a list of them
            close_effect_floating = "fire", -- the same for floating windows
            close_duration = 0,             -- ms, 0 for the default of the effect
            close_duration_floating = 0,
        },
    },
})
```

If there is a list, a random effect of it is used each time a window closes. Without the
`_floating` settings, floating windows use the other ones. Windows with the
`no_anim` rule have no effect, and `animations.enabled = false` turns all of them off.

### Settings of the effects

The numbers and switches of the effects can be changed as well. They are named like in Burn My
Windows, but with `_` instead of `-`. With these, `tv` collapses to a glowing line and then to
a dot:

```lua
hl.config({
    plugin = {
        burn_my_windows = {
            tv_scaling = 0.05,      -- 0.01 to 1, default 0.5
            tv_glowing_line = true, -- default false
        },
    },
})
```

[src/settings.hpp](src/settings.hpp) lists all of them with their default, minimum and maximum.
Colors can not be changed yet.

## How it works

1. When a window closes, Hyprland emits an event before it takes the snapshot for its own
   animation. The plugin takes a snapshot itself, and sets `no_anim` for the window until it
   is closed, so that Hyprland skips its animation.
2. It adds its own `IFadeout` to Hyprland's list of closing windows. Hyprland draws it at the
   right place between the other windows.
3. Before each frame, the shader draws the snapshot to the framebuffer of the fadeout.

No functions of Hyprland are hooked. But the plugin uses internal classes, so it may have to
be changed for new versions of Hyprland.

## Limitations

- Only closing windows, not opening.
- A window on two monitors only has the effect on one of them, like Hyprland's own animation.
- The blur behind transparent windows disappears when the effect starts.
- With HDR or 10 bit monitors, the colors of the effects may be wrong.
- Not included: effects which draw outside of the window, load images, draw behind the window
  or follow the pointer.

## License

GPL-3.0-or-later, like Burn My Windows. `shaders/crt.frag` is based on Noctalia, which is
under the [MIT license](LICENSES/Noctalia-MIT.txt).
