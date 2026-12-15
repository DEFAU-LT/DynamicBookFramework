#include "engine/PageDiagnostics.h"

#include "Settings.h"

#include <REX/W32/D3D11.h>

#include <atomic>
#include <bit>
#include <cstring>

namespace engine::PageDiagnostics
{
    namespace
    {
        namespace W = REX::W32;

        constexpr int kFramesUntilRecord = 90;  // ~1.5 s: the book has opened, the note has landed

        std::atomic_int g_countdown{ -1 };   // frames until the next record, -1 none
        bool            g_recording{ false };  // this frame (render thread only)
        int             g_records{ 0 };        // so a long session cannot fill the log

        RE::BSGraphics::RendererData* Data() { return RE::BSGraphics::Renderer::GetRendererDataSingleton(); }

        W::ID3D11DeviceContext* Context()
        {
            auto* data = Data();
            return data ? reinterpret_cast<W::ID3D11DeviceContext*>(data->context) : nullptr;
        }

        W::ID3D11Device* Device()
        {
            auto* data = Data();
            return data ? reinterpret_cast<W::ID3D11Device*>(data->forwarder) : nullptr;
        }

        // which of the renderer's targets a view belongs to (0x69..0x6C: the page images)
        std::string TargetName(const void* a_view)
        {
            if (!a_view) {
                return "none";
            }
            if (auto* data = Data()) {
                for (std::size_t i = 0; i < std::size(data->renderTargets); ++i) {
                    if (static_cast<const void*>(data->renderTargets[i].RTV) == a_view) {
                        return std::format("target {:X}", i);
                    }
                }
            }
            return std::format("view {:X} (not a renderer target)", reinterpret_cast<std::uintptr_t>(a_view));
        }

        void LogState(std::string_view a_label)
        {
            auto* ctx = Context();
            if (!ctx) {
                logger::info("[diag] {}: no device context", a_label);
                return;
            }
            // where it draws
            W::ID3D11RenderTargetView* rtv[1]{};
            W::ID3D11DepthStencilView* dsv = nullptr;
            ctx->OMGetRenderTargets(1, rtv, &dsv);
            logger::info("[diag] {}: drawing into {}, depth-stencil {}", a_label, TargetName(rtv[0]), dsv ? "bound" : "none");
            if (rtv[0]) {
                rtv[0]->Release();
            }
            if (dsv) {
                dsv->Release();
            }
            // blending
            W::ID3D11BlendState* blend = nullptr;
            float                factor[4]{};
            std::uint32_t        sampleMask = 0;
            ctx->OMGetBlendState(&blend, factor, &sampleMask);
            if (blend) {
                W::D3D11_BLEND_DESC desc{};
                blend->GetDesc(&desc);
                const auto& rt = desc.renderTarget[0];
                logger::info("[diag]   blend: on {} colour src {} dst {} op {} | alpha src {} dst {} op {} | write mask {:X} | alpha-to-coverage {} | "
                             "factor ({:.2f},{:.2f},{:.2f},{:.2f}) sample mask {:X}",
                    rt.blendEnable, static_cast<int>(rt.srcBlend), static_cast<int>(rt.destBlend), static_cast<int>(rt.blendOp),
                    static_cast<int>(rt.srcBlendAlpha), static_cast<int>(rt.destBlendAlpha), static_cast<int>(rt.blendOpAlpha), rt.renderTargetWriteMask,
                    desc.alphaToCoverageEnable, factor[0], factor[1], factor[2], factor[3], sampleMask);
                blend->Release();
            } else {
                logger::info("[diag]   blend: default (off, write all)");
            }
            // depth and stencil
            W::ID3D11DepthStencilState* depth = nullptr;
            std::uint32_t               stencilRef = 0;
            ctx->OMGetDepthStencilState(&depth, &stencilRef);
            if (depth) {
                W::D3D11_DEPTH_STENCIL_DESC desc{};
                depth->GetDesc(&desc);
                logger::info("[diag]   depth: test {} write {} func {} | stencil {} read {:X} write {:X} ref {} front fail {} depthfail {} pass {} func {}",
                    desc.depthEnable, static_cast<int>(desc.depthWriteMask), static_cast<int>(desc.depthFunc), desc.stencilEnable, desc.stencilReadMask,
                    desc.stencilWriteMask, stencilRef, static_cast<int>(desc.frontFace.stencilFailOp), static_cast<int>(desc.frontFace.stencilDepthFailOp),
                    static_cast<int>(desc.frontFace.stencilPassOp), static_cast<int>(desc.frontFace.stencilFunc));
                depth->Release();
            } else {
                logger::info("[diag]   depth: default (test on, less; stencil off)");
            }
            // rasterizer, viewport, scissor
            W::ID3D11RasterizerState* raster = nullptr;
            ctx->RSGetState(&raster);
            bool scissorOn = false;
            if (raster) {
                W::D3D11_RASTERIZER_DESC desc{};
                raster->GetDesc(&desc);
                scissorOn = desc.scissorEnable != 0;
                logger::info("[diag]   raster: fill {} cull {} front-ccw {} depth clip {} scissor {}", static_cast<int>(desc.fillMode),
                    static_cast<int>(desc.cullMode), desc.frontCounterClockwise, desc.depthClipEnable, desc.scissorEnable);
                raster->Release();
            } else {
                logger::info("[diag]   raster: default (solid, cull back, no scissor)");
            }
            // what it draws with: the vertices' shape (topology), layout, buffers, shaders, first texture
            W::D3D11_PRIMITIVE_TOPOLOGY topology{};
            ctx->IAGetPrimitiveTopology(&topology);
            W::ID3D11InputLayout* layout = nullptr;
            ctx->IAGetInputLayout(&layout);
            W::ID3D11Buffer* vb = nullptr;
            std::uint32_t    stride = 0, offset = 0;
            ctx->IAGetVertexBuffers(0, 1, &vb, &stride, &offset);
            W::ID3D11Buffer* ib = nullptr;
            W::DXGI_FORMAT   ibFormat{};
            std::uint32_t    ibOffset = 0;
            ctx->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
            W::ID3D11VertexShader* vs = nullptr;
            ctx->VSGetShader(&vs, nullptr, nullptr);
            W::ID3D11PixelShader* ps = nullptr;
            ctx->PSGetShader(&ps, nullptr, nullptr);
            W::ID3D11ShaderResourceView* srv = nullptr;
            ctx->PSGetShaderResources(0, 1, &srv);
            W::ID3D11SamplerState* sampler = nullptr;
            ctx->PSGetSamplers(0, 1, &sampler);
            const auto ptr = [](const void* a_p) { return reinterpret_cast<std::uintptr_t>(a_p); };
            logger::info("[diag]   input: topology {} layout {:X} vertices {:X} stride {} offset {} indices {:X} format {} offset {} | vs {:X} ps {:X} "
                         "texture0 {:X} sampler0 {:X}",
                static_cast<int>(topology), ptr(layout), ptr(vb), stride, offset, ptr(ib), static_cast<int>(ibFormat), ibOffset, ptr(vs), ptr(ps), ptr(srv),
                ptr(sampler));
            for (W::IUnknown* com : std::initializer_list<W::IUnknown*>{ layout, vb, ib, vs, ps, srv, sampler }) {
                if (com) {
                    com->Release();
                }
            }
            std::uint32_t      viewports = 4;
            W::D3D11_VIEWPORT  vp[4]{};
            ctx->RSGetViewports(&viewports, vp);
            for (std::uint32_t i = 0; i < viewports; ++i) {
                logger::info("[diag]   viewport {}: ({:.0f},{:.0f}) {:.0f}x{:.0f} depth {:.2f}..{:.2f}", i, vp[i].topLeftX, vp[i].topLeftY, vp[i].width,
                    vp[i].height, vp[i].minDepth, vp[i].maxDepth);
            }
            std::uint32_t rects = 4;
            W::D3D11_RECT rc[4]{};
            ctx->RSGetScissorRects(&rects, rc);
            for (std::uint32_t i = 0; i < rects; ++i) {
                logger::info("[diag]   scissor {}{}: ({},{})..({},{})", i, scissorOn ? "" : " (not used)", rc[i].x1, rc[i].y1, rc[i].x2, rc[i].y2);
            }
        }

        float Half(std::uint16_t a_h)
        {
            const std::uint32_t sign = (a_h & 0x8000u) << 16;
            const std::uint32_t exp = (a_h >> 10) & 0x1F;
            const std::uint32_t man = a_h & 0x3FF;
            std::uint32_t       bits;
            if (exp == 0) {
                bits = sign;  // zero (denormals as zero)
            } else if (exp == 31) {
                bits = sign | 0x7F800000u | (man << 13);
            } else {
                bits = sign | ((exp + 112) << 23) | (man << 13);
            }
            return std::bit_cast<float>(bits);
        }

        // A few pixels of one renderer target, copied back from the graphics card.
        void LogPixels(std::size_t a_target, std::string_view a_label)
        {
            auto* data = Data();
            auto* ctx = Context();
            auto* device = Device();
            if (!data || !ctx || !device || a_target >= std::size(data->renderTargets)) {
                return;
            }
            auto* texture = reinterpret_cast<W::ID3D11Texture2D*>(data->renderTargets[a_target].texture);
            if (!texture) {
                logger::info("[diag] {}: target {:X} has no texture", a_label, a_target);
                return;
            }
            W::D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            const auto format = static_cast<int>(desc.format);
            if (desc.sampleDesc.count > 1) {
                logger::info("[diag] {}: target {:X} {}x{} format {} is multisampled, not read", a_label, a_target, desc.width, desc.height, format);
                return;
            }
            W::D3D11_TEXTURE2D_DESC staging = desc;
            staging.usage = W::D3D11_USAGE_STAGING;
            staging.bindFlags = 0;
            staging.cpuAccessFlags = W::D3D11_CPU_ACCESS_READ;
            staging.miscFlags = 0;
            W::ID3D11Texture2D* copy = nullptr;
            if (device->CreateTexture2D(&staging, nullptr, &copy) < 0 || !copy) {
                logger::info("[diag] {}: target {:X}: no staging copy (format {})", a_label, a_target, format);
                return;
            }
            ctx->CopyResource(copy, texture);
            W::D3D11_MAPPED_SUBRESOURCE mapped{};
            if (ctx->Map(copy, 0, W::D3D11_MAP_READ, 0, &mapped) < 0 || !mapped.data) {
                logger::info("[diag] {}: target {:X}: could not be read", a_label, a_target);
                copy->Release();
                return;
            }
            // 28/29 RGBA8, 87/91 BGRA8, 24 R10G10B10A2, 10 RGBA16 float
            const bool rgba8 = format == 28 || format == 29;
            const bool bgra8 = format == 87 || format == 91;
            const bool rgb10 = format == 24;
            const bool half4 = format == 10;
            std::string samples;
            constexpr float kAt[][2]{ { 0.10f, 0.10f }, { 0.50f, 0.10f }, { 0.90f, 0.10f }, { 0.10f, 0.50f }, { 0.50f, 0.50f }, { 0.90f, 0.50f },
                { 0.10f, 0.90f }, { 0.50f, 0.90f }, { 0.90f, 0.90f }, { 0.30f, 0.30f }, { 0.70f, 0.70f }, { 0.70f, 0.30f } };
            for (const auto& at : kAt) {
                const auto x = std::min<std::uint32_t>(desc.width - 1, static_cast<std::uint32_t>(at[0] * desc.width));
                const auto y = std::min<std::uint32_t>(desc.height - 1, static_cast<std::uint32_t>(at[1] * desc.height));
                const auto* row = static_cast<const std::uint8_t*>(mapped.data) + static_cast<std::size_t>(y) * mapped.rowPitch;
                float       r = 0, g = 0, b = 0, a = 0;
                if (rgba8 || bgra8) {
                    const auto* p = row + x * 4;
                    r = p[rgba8 ? 0 : 2] / 255.0f;
                    g = p[1] / 255.0f;
                    b = p[rgba8 ? 2 : 0] / 255.0f;
                    a = p[3] / 255.0f;
                } else if (rgb10) {
                    std::uint32_t v;
                    std::memcpy(&v, row + x * 4, 4);
                    r = (v & 0x3FF) / 1023.0f;
                    g = ((v >> 10) & 0x3FF) / 1023.0f;
                    b = ((v >> 20) & 0x3FF) / 1023.0f;
                    a = (v >> 30) / 3.0f;
                } else if (half4) {
                    std::uint16_t h[4];
                    std::memcpy(h, row + x * 8, 8);
                    r = Half(h[0]);
                    g = Half(h[1]);
                    b = Half(h[2]);
                    a = Half(h[3]);
                } else {
                    samples = " (format not decoded)";
                    break;
                }
                samples += std::format(" ({:.2f},{:.2f})=[{:.2f} {:.2f} {:.2f} a{:.2f}]", at[0], at[1], r, g, b, a);
            }
            ctx->Unmap(copy, 0);
            copy->Release();
            logger::info("[diag] {}: target {:X} {}x{} format {}:{}", a_label, a_target, desc.width, desc.height, format, samples);
        }

        // the book model's pages, as the renderer sees them
        void LogPages(RE::BookMenu* a_menu)
        {
            auto& data = a_menu->GetRuntimeData();
            auto* model = data.bookModel.get();
            const auto* book = RE::BookMenu::GetTargetForm();
            logger::info("[diag] ===== book '{}' {:08X}, model '{}', {} page images, paper texture '{}' =====", book && book->GetName() ? book->GetName() : "?",
                book ? book->GetFormID() : 0, model && model->name.c_str() ? model->name.c_str() : "?", data.numRenderTargets,
                data.pageTexture && data.pageTexture->name.c_str() ? data.pageTexture->name.c_str() : "none");
            if (!model) {
                return;
            }
            for (const auto* name : { "Base Page1", "Base Page2", "Base Page3", "Base Page4", "PageText", "BottomPage:1" }) {
                auto* part = model->GetObjectByName(RE::BSFixedString(name));
                auto* geo = part ? part->AsGeometry() : nullptr;
                if (!geo) {
                    continue;
                }
                auto&       g = geo->GetGeometryRuntimeData();
                auto*       shader = g.shaderProperty.get();
                auto*       material = shader ? shader->GetBaseMaterial() : nullptr;
                // raw reads: BSShaderProperty flags at +0x38, NiAlphaProperty flags at +0x30 / threshold +0x32
                const auto  shaderFlags = shader ? *reinterpret_cast<const std::uint64_t*>(reinterpret_cast<std::uintptr_t>(shader) + 0x38) : 0;
                auto*       alpha = g.alphaProperty.get();
                const auto  alphaFlags = alpha ? *reinterpret_cast<const std::uint16_t*>(reinterpret_cast<std::uintptr_t>(alpha) + 0x30) : 0;
                const auto  alphaRef = alpha ? *reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(alpha) + 0x32) : 0;
                std::string what = "no material";
                if (material && material->GetType() == RE::BSShaderMaterial::Type::kLighting) {
                    auto* m = static_cast<RE::BSLightingShaderMaterialBase*>(material);
                    what = std::format("lighting, page image {:X}, diffuse '{}', uv scale ({:.3f},{:.3f}) offset ({:.3f},{:.3f})", m->diffuseRenderTargetSourceIndex,
                        m->diffuseTexture && m->diffuseTexture->name.c_str() ? m->diffuseTexture->name.c_str() : "none", m->texCoordScale[0].x,
                        m->texCoordScale[0].y, m->texCoordOffset[0].x, m->texCoordOffset[0].y);
                } else if (material) {
                    what = std::format("material type {}", static_cast<int>(material->GetType()));
                }
                logger::info("[diag] part '{}': {} | shader flags {:016X} | alpha {} flags {:04X} ref {} | hidden {}", name, what, shaderFlags,
                    alpha ? "yes" : "no", alphaFlags, alphaRef, part->GetAppCulled());
            }
        }

        std::uint32_t g_firstPage = 0x69;  // the first page image's render target (read from the call site)

        // The paper copy inside BookMenu's page rendering (AE 51052 / SE 50121, same function by the
        // SE<->AE ID map and its size): a CALL (E8 rel32) shortly after `mov edx, 0x22` (the copy effect)
        // and `lea r9d, [reg + first page]` (the page image). AE: at +0x6C. Searched for, not assumed,
        // so the SE build (not disassembled here) is found the same way; not found: no hook.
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
            // ImageSpaceManager: effect 0x22 copies the book's paper texture into page image a_target
            //
            // The fix: the first page's paper is copied right after the 3D scene and always lands whole;
            // the later pages' paper is copied right after Scaleform drew the previous page, which can
            // leave the vertices' shape (topology) as lines: the paper's quad then came out as a few lines
            // (the black right page with its diagonal paper line). Each later copy gets the first one's
            // topology back. (Diagnostic log: [diag] input topology.)
            static std::uintptr_t Thunk(void* a_manager, std::uint32_t a_effect, void* a_source, std::uint32_t a_target, std::uint64_t a_arg5)
            {
                // Measured: before the first copy no topology is set and the copy sets triangle list (4) for
                // itself; before a later copy Scaleform has left line strip (3) and the copy keeps it (the
                // renderer believes triangle list is still set): the paper's quad was drawn as lines.
                static W::D3D11_PRIMITIVE_TOPOLOGY good = static_cast<W::D3D11_PRIMITIVE_TOPOLOGY>(4);  // triangle list
                auto* ctx = Context();
                if (ctx && a_target != g_firstPage) {
                    W::D3D11_PRIMITIVE_TOPOLOGY now{};
                    ctx->IAGetPrimitiveTopology(&now);
                    if (now != good) {
                        if (g_recording) {
                            logger::info("[diag] page image {:X}: topology {} -> {} (as the first page's copy used)", a_target, static_cast<int>(now),
                                static_cast<int>(good));
                        }
                        ctx->IASetPrimitiveTopology(good);
                    }
                }
                if (g_recording) {
                    LogState(std::format("page image {:X}, before the paper", a_target));
                }
                const auto result = _original(a_manager, a_effect, a_source, a_target, a_arg5);
                if (ctx && a_target == g_firstPage) {
                    W::D3D11_PRIMITIVE_TOPOLOGY used{};
                    ctx->IAGetPrimitiveTopology(&used);
                    if (static_cast<int>(used) >= 4) {
                        good = used;  // what the copy set for itself (triangles)
                    }
                }
                if (g_recording) {
                    LogState(std::format("page image {:X}, after the paper", a_target));
                    LogPixels(a_target, std::format("page image {:X} with its paper only", a_target));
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
        logger::info("Hooked the book pages' paper copy at +0x{:X}, first page image {:X} (page topology fix{})", *at, g_firstPage,
            Settings::Get().debug ? ", black page diagnostic on" : "");
    }

    void ArmSoon()
    {
        if (Settings::Get().debug && g_records < 12) {
            g_countdown = kFramesUntilRecord;
        }
    }

    void BeginFrame(RE::BookMenu* a_menu)
    {
        g_recording = false;
        if (g_countdown.load() < 0 || --g_countdown > 0) {
            return;
        }
        g_countdown = -1;
        ++g_records;
        g_recording = true;
        LogPages(a_menu);
        LogState("before the pages are drawn");
    }

    void EndFrame()
    {
        if (!g_recording) {
            return;
        }
        for (std::size_t target = 0x69; target <= 0x6C; ++target) {
            LogPixels(target, "after the frame (paper and text)");
        }
        logger::info("[diag] ===== end =====");
        g_recording = false;
    }
}
