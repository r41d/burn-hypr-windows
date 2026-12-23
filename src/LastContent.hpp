#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>

// Some programs (e.g. foot) remove the content of their window before they close it. Then there
// would be nothing left to draw but the border. So this remembers the last content of windows.
namespace LastContent {
    void track(PHLWINDOW window);
    void forget(PHLWINDOW window);
    void clear();

    // Puts the last content back while this exists.
    class CRestore {
      public:
        explicit CRestore(PHLWINDOW window);
        ~CRestore();
        CRestore(const CRestore&)            = delete;
        CRestore& operator=(const CRestore&) = delete;

      private:
        PHLWINDOWREF m_window; // only set if the content was restored
    };
}
