#pragma once
// Exact float comparisons made on purpose ("is it exactly 0", "did it change at all"): JUCE's warning flags include
// -Wfloat-equal, which flags every == / != on floats. These give exactly what == / != give, NaN included (a NaN
// "last value" means "never set": differs() must say true for it, or the first update never happens).
namespace fcmp
{
template <typename T> constexpr bool same (T a, T b) noexcept    { return a <= b && a >= b; }   // a == b (false for NaN)
template <typename T> constexpr bool differs (T a, T b) noexcept { return ! same (a, b); }      // a != b (true for NaN)
template <typename T> constexpr bool isZero (T v) noexcept       { return same (v, T (0)); }    // v == 0
} // namespace fcmp
