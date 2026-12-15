#pragma once
#include <cstdint>
#include <format>
#include <string>
namespace REL
{
    struct VariantID
    {
        constexpr VariantID(std::uint64_t, std::uint64_t, std::uint64_t) {}
    };
    struct ID
    {
        explicit constexpr ID(std::uint64_t) {}
    };
    struct Version
    {
        std::string string() const { return {}; }
    };
    struct Module
    {
        static Module& get();
        static bool    IsAE();
        static bool    IsVR();
        Version        version() const;
    };
    template <class T>
    class Relocation;
    template <class R, class... Args>
    class Relocation<R(Args...)>
    {
    public:
        Relocation() = default;
        explicit Relocation(ID) {}
        explicit Relocation(std::uintptr_t) {}
        Relocation& operator=(std::uintptr_t) { return *this; }
        R           operator()(Args... a_args) const;
    };
    template <>
    class Relocation<std::uintptr_t>
    {
    public:
        explicit Relocation(VariantID) {}
        explicit Relocation(ID) {}
        Relocation(ID, std::ptrdiff_t) {}
        std::uintptr_t address() const { return 0; }
        template <class F>
        std::uintptr_t write_vfunc(std::size_t, F) { return 0; }
        template <std::size_t N, class F>
        std::uintptr_t write_call(F) { return 0; }
    };
}
template <>
struct std::formatter<REL::Version> : std::formatter<std::string>
{
    auto format(const REL::Version& v, auto& ctx) const { return std::formatter<std::string>::format(v.string(), ctx); }
};
