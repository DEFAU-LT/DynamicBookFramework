#include "engine/PageFix.h"

#include <REX/W32/D3D11.h>

namespace engine::PageFix
{
    namespace
    {
        namespace W = REX::W32;

        std::uint32_t g_firstPage = 0x69;  // the first page image's render target (read from the call site)

        W::ID3D11DeviceContext* Context()
        {
            auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
            return data ? reinterpret_cast<W::ID3D11DeviceContext*>(data->context) : nullptr;
        }

        // The paper copy inside BookMenu's page rendering (AE 51052 / SE 50121, same function by the
        // SE<->AE ID map and its size): a CALL (E8 rel32) shortly after `mov edx, 0x22` (the copy effect)
        // and `lea r9d, [reg + first page]` (the page image). AE: at +0x6C. Searched for, not assumed,
        // so the SE build is found the same way; not found: no hook.
        std::optional<std::size_t> FindPaperCopy(std::uintptr_t a_function, std::size_t a_length)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 16; i + 5 <= a_length; ++i) {
                if (code[i] != 0xE8) {
                    continue;
                }
                bool effect = false;
                for (std::size_t j = i - 16; j + 5 <= i; ++j) {
                    effect = effect || (code[j] == 0xBA && code[j + 1] == 0x22 && code[j + 2] == 0 && code[j + 3] == 0 && code[j + 4] == 0);
                }
                if (!effect) {
                    continue;
                }
                for (std::size_t j = i >= 40 ? i - 40 : 0; j + 4 <= i; ++j) {
                    // lea r9d, [reg + disp8]: 44 8D modrm(mod 01, reg r9, rm != rsp) disp8
                    const auto modrm = code[j + 2];
                    if (code[j] == 0x44 && code[j + 1] == 0x8D && (modrm & 0xF8) == 0x48 && (modrm & 7) != 4) {
                        g_firstPage = code[j + 3];
                        return i;
                    }
                }
            }
            return std::nullopt;
        }

        struct CopyPaper
        {
            // ImageSpaceManager: effect 0x22 copies the book's paper texture into page image a_target.
            // Before the first copy no topology is set and the copy sets triangle list for itself; before
            // a later copy Scaleform may have left line strip, which the renderer does not notice.
            static std::uintptr_t Thunk(void* a_manager, std::uint32_t a_effect, void* a_source, std::uint32_t a_target, std::uint64_t a_arg5)
            {
                static W::D3D11_PRIMITIVE_TOPOLOGY good = static_cast<W::D3D11_PRIMITIVE_TOPOLOGY>(4);  // triangle list
                auto* ctx = Context();
                if (ctx && a_target != g_firstPage) {
                    W::D3D11_PRIMITIVE_TOPOLOGY now{};
                    ctx->IAGetPrimitiveTopology(&now);
                    if (now != good) {
                        ctx->IASetPrimitiveTopology(good);
                    }
                }
                const auto result = _original(a_manager, a_effect, a_source, a_target, a_arg5);
                if (ctx && a_target == g_firstPage) {
                    W::D3D11_PRIMITIVE_TOPOLOGY used{};
                    ctx->IAGetPrimitiveTopology(&used);
                    if (static_cast<int>(used) >= 4) {
                        good = used;  // what the copy set for itself (triangles)
                    }
                }
                return result;
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };
    }

    void Install()
    {
        if (REL::Module::IsVR()) {
            return;  // VR's book menu is its own: not looked at
        }
        // BookMenu::RenderPagesToTargets: AE 51052, SE 50121; the paper copy's call found in it (AE: +0x6C)
        const REL::ID                          id{ REL::Module::IsAE() ? 51052u : 50121u };
        const REL::Relocation<std::uintptr_t> function{ id };
        const auto                             at = FindPaperCopy(function.address(), 0x140);
        if (!at) {
            logger::warn("Page fix: the paper copy was not found in this game version; pages may draw black after a note or picture");
            return;
        }
        REL::Relocation<std::uintptr_t> site{ id, static_cast<std::ptrdiff_t>(*at) };
        CopyPaper::_original = site.write_call<5>(CopyPaper::Thunk);
        logger::info("Hooked the book pages' paper copy at +0x{:X}, first page image {:X} (black page fix)", *at, g_firstPage);
    }
}
