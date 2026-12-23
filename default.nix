# Build with: pkgs.hyprlandPlugins.callPackage or pkgs.callPackage ./. { }
{ lib, hyprlandPlugins, cmake, fetchgit, runCommand }:

let
  # src/settings.hpp is made for this commit, see generate-settings.py for updating it.
  burn-my-windows = fetchgit {
    url = "https://github.com/Schneegans/Burn-My-Windows";
    rev = "7d83cd10e423a11f560aec03888aa2e402191468"; # main, 2026-11-22
    hash = "sha256-ErmpwuctW6bQx+BgxMOfudbMf3zwXQeHbpOmP760sSQ=";
  };
  shaders = runCommand "burn-hypr-windows-shaders" { } ''
    mkdir $out
    cp ${burn-my-windows}/resources/shaders/* ${./shaders}/* $out/
  '';
in
hyprlandPlugins.mkHyprlandPlugin {
  pluginName = "burn-my-windows";
  version = "0.1";

  src = lib.fileset.toSource {
    root = ./.;
    fileset = lib.fileset.unions [ ./CMakeLists.txt ./src ];
  };

  nativeBuildInputs = [ cmake ];
  cmakeFlags = [ (lib.cmakeFeature "SHADER_DIR" "${shaders}") ];

  meta = {
    description = "Burn My Windows effects for Hyprland";
    license = lib.licenses.gpl3Plus;
  };
}
