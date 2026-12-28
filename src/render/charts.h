#pragma once
#include "typeset.h"
#include <optional>

namespace inkk {
// The additional Mermaid families use a bounded, line-oriented parser and Qt
// vector primitives. Return nullopt to pass other kinds to the bundled engine.
std::optional<Figure> nativeChart(const QString &source, const Theme &palette);
}
