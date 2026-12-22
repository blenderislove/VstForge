#pragma once
// Exact float comparisons made on purpose ("is it exactly 0", "did it change at all"): JUCE's warning flags include
// -Wfloat-equal, which flags every == / != on floats. These say the same without the warning.
namespace fcmp
{
template <typename T> constexpr bool isZero (T v) noexcept { return ! (v < T (0) || v > T (0)); }
template <typename T> constexpr bool same (T a, T b) noexcept { return ! (a < b || a > b); }
template <typename T> constexpr bool differs (T a, T b) noexcept { return a < b || a > b; }
} // namespace fcmp
