#pragma once
#include <QKeySequence>

namespace inkk::shortcuts {
// Qt's portable Ctrl maps to Command and Meta maps to Control on macOS.
// Leave Command+H, Command+Tab and Option+Left/Right to the OS/text editor.
#ifdef Q_OS_MACOS
inline constexpr auto replace="Ctrl+Alt+F";
inline constexpr auto back="Ctrl+[";
inline constexpr auto forward="Ctrl+]";
inline constexpr auto nextTab="Meta+Tab";
inline constexpr auto prevTab="Meta+Shift+Tab";
inline constexpr auto primary="Command";
#else
inline constexpr auto replace="Ctrl+H";
inline constexpr auto back="Alt+Left";
inline constexpr auto forward="Alt+Right";
inline constexpr auto nextTab="Ctrl+Tab";
inline constexpr auto prevTab="Ctrl+Shift+Tab";
inline constexpr auto primary="Ctrl";
#endif

inline QString native(const QKeySequence &sequence)
{
    return sequence.toString(QKeySequence::NativeText);
}
} // namespace inkk::shortcuts
