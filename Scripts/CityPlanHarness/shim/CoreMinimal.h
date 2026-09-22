// Host-compile shim. Only the declarations VoyagerCityPlan.h actually uses.
#pragma once
#include <cstdint>
#include <cmath>
#include <algorithm>

using int32 = std::int32_t;
using uint32 = std::uint32_t;
using int64 = std::int64_t;
using uint64 = std::uint64_t;
using uint8 = std::uint8_t;
using TCHAR = wchar_t;
#define TEXT(x) L##x
static constexpr int32 INDEX_NONE = -1;

struct FMath
{
    template<typename T> static T Max(T A, T B) { return A > B ? A : B; }
    template<typename T> static T Min(T A, T B) { return A < B ? A : B; }
    template<typename T> static T Clamp(T V, T Lo, T Hi) { return V < Lo ? Lo : (V > Hi ? Hi : V); }
    static double Abs(double V) { return V < 0 ? -V : V; }
    static int32 Abs(int32 V) { return V < 0 ? -V : V; }
    static double Cos(double V) { return std::cos(V); }
    static double Sin(double V) { return std::sin(V); }
    static double Sqrt(double V) { return std::sqrt(V); }
    static double Pow(double A, double B) { return std::pow(A,B); }
    static int32 CeilToInt(double V) { return int32(std::ceil(V)); }
    static int32 RoundToInt(double V) { return int32(std::floor(V + 0.5)); }
    static int32 FloorToInt(double V) { return int32(std::floor(V)); }
};
