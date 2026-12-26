#include "engine/BookScene.h"

namespace engine::BookScene
{
    namespace
    {
        float HalfToFloat(std::uint16_t a_h)
        {
            const std::uint32_t sign = (a_h & 0x8000u) << 16;
            std::uint32_t       exp = (a_h >> 10) & 0x1F;
            std::uint32_t       mant = a_h & 0x3FF;
            std::uint32_t       bits;
            if (exp == 0) {
                if (mant == 0) {
                    bits = sign;
                } else {  // subnormal
                    exp = 127 - 15 + 1;
                    while ((mant & 0x400) == 0) {
                        mant <<= 1;
                        --exp;
                    }
                    mant &= 0x3FF;
                    bits = sign | (exp << 23) | (mant << 13);
                }
            } else if (exp == 31) {
                bits = sign | 0x7F800000u | (mant << 13);
            } else {
                bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
            }
            float f;
            std::memcpy(&f, &bits, sizeof(f));
            return f;
        }


        RE::NiCamera* UICamera()
        {
            auto* ui = RE::UIRenderManager::GetSingleton();
            return ui ? ui->camera.get() : nullptr;
        }

        struct Layout
        {
            std::uint32_t stride, pos, uv, skin;
            bool          hasUV, skinned, fullPrecision;
            std::uint64_t raw;
        };

        Layout ReadLayout(const RE::BSGraphics::VertexDesc& a_desc)
        {
            std::uint64_t d = 0;
            std::memcpy(&d, &a_desc, sizeof(d));
            const std::uint64_t flags = d >> 44;
            Layout l{ static_cast<std::uint32_t>(d & 0xF) * 4, static_cast<std::uint32_t>((d >> 4) & 0xF) * 4,
                static_cast<std::uint32_t>((d >> 8) & 0xF) * 4, static_cast<std::uint32_t>((d >> 28) & 0xF) * 4, (flags & 0x2) != 0,
                (flags & 0x40) != 0, (flags & 0x400) != 0, d };
            // the flag is not reliable for skinned partitions: 16 bytes of position = 4 floats, 8 = 4 halves
            if (l.hasUV && l.uv > l.pos) {
                l.fullPrecision = (l.uv - l.pos) >= 16;
            }
            return l;
        }

        RE::NiPoint3 ReadPosition(const std::uint8_t* a_v, const Layout& a_l)
        {
            float p[3];
            if (a_l.fullPrecision) {
                std::memcpy(p, a_v + a_l.pos, sizeof(p));
            } else {
                std::uint16_t h[3];
                std::memcpy(h, a_v + a_l.pos, sizeof(h));
                for (int k = 0; k < 3; ++k) {
                    p[k] = HalfToFloat(h[k]);
                }
            }
            return { p[0], p[1], p[2] };
        }

        std::pair<float, float> ReadUV(const std::uint8_t* a_v, const Layout& a_l)
        {
            std::uint16_t t[2];
            std::memcpy(t, a_v + a_l.uv, sizeof(t));
            return { HalfToFloat(t[0]), HalfToFloat(t[1]) };
        }

        RE::NiPoint3 Add(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
        RE::NiPoint3 Scale(const RE::NiPoint3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
        RE::NiPoint3 Sub(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
        float        Dot(const RE::NiPoint3& a, const RE::NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        RE::NiPoint3 Cross(const RE::NiPoint3& a, const RE::NiPoint3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

        // A posed vertex: skinned like the GPU does it, sum of weight * (bone world * skin-to-bone) * position.
        struct Vertex
        {
            RE::NiPoint3 world;
            float        u{ 0 }, v{ 0 };
            float        sx{ -1 }, sy{ -1 }, sz{ 0 };
        };

        // Collects the geometry's vertices in world space, posed. Empty when it holds no readable data.
        std::vector<Vertex> PosedVertices(RE::BSGeometry* a_geo, std::string& a_info, std::vector<std::uint16_t>* a_triangles = nullptr)
        {
            std::vector<Vertex> out;
            auto&               data = a_geo->GetGeometryRuntimeData();
            auto*               skin = data.skinInstance.get();
            auto*               camera = UICamera();

            const std::uint8_t* raw = nullptr;
            std::uint32_t       count = 0;
            Layout              layout = ReadLayout(data.vertexDesc);
            const RE::NiSkinPartition::Partition* part = nullptr;
            if (skin && skin->skinPartition && skin->skinPartition->numPartitions > 0) {
                auto* partition = skin->skinPartition.get();
                part = &partition->partitions[0];
                raw = part->buffData ? part->buffData->rawVertexData : nullptr;
                count = partition->vertexCount;
                layout = ReadLayout(part->vertexDesc);
                if (a_triangles && part->triList) {
                    a_triangles->assign(part->triList, part->triList + static_cast<std::size_t>(part->triangles) * 3);
                }
                a_info = std::format("skin: partitions={} vertices={} bones={} partitionBones={} bonesPerVertex={} triangles={}", partition->numPartitions,
                    partition->vertexCount, skin->skinData ? skin->skinData->GetBoneCount() : 0, part->numBones, part->bonesPerVertex, part->triangles);
            } else if (auto* tri = a_geo->AsTriShape(); tri && data.rendererData) {
                raw = data.rendererData->rawVertexData;
                count = tri->GetTrishapeRuntimeData().vertexCount;
                if (a_triangles && data.rendererData->rawIndexData) {
                    const auto* idx = data.rendererData->rawIndexData;
                    a_triangles->assign(idx, idx + static_cast<std::size_t>(tri->GetTrishapeRuntimeData().triangleCount) * 3);
                }
                a_info = std::format("static: vertices={}", count);
            }
            a_info += std::format(" desc={:016X} pos@{} uv@{} skin@{} stride={} skinnedLayout={} fullPrecision={} uv={} raw={}", layout.raw, layout.pos, layout.uv, layout.skin, layout.stride, layout.skinned, layout.fullPrecision,
                layout.hasUV, raw != nullptr);
            if (!raw || layout.stride == 0 || count == 0) {
                return out;
            }
            auto* skinData = skin ? skin->skinData.get() : nullptr;
            out.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* v = raw + static_cast<std::size_t>(i) * layout.stride;
                const auto  local = ReadPosition(v, layout);
                Vertex      vert;
                if (skin && skinData && layout.skinned) {
                    std::uint16_t w[4];
                    std::uint8_t  b[4];
                    std::memcpy(w, v + layout.skin, sizeof(w));
                    std::memcpy(b, v + layout.skin + 8, sizeof(b));
                    RE::NiPoint3 sum{ 0, 0, 0 };
                    for (int k = 0; k < 4; ++k) {
                        const float weight = HalfToFloat(w[k]);
                        if (weight <= 0.0f) {
                            continue;
                        }
                        std::uint32_t bone = b[k];
                        if (part && part->bones && bone < part->numBones) {
                            bone = part->bones[bone];
                        }
                        if (bone >= skinData->GetBoneCount() || !skin->bones[bone]) {
                            continue;
                        }
                        const auto toWorld = skin->bones[bone]->world * skinData->GetBoneDataSkinToBone(bone);
                        sum = Add(sum, Scale(toWorld * local, weight));
                    }
                    vert.world = sum;
                } else {
                    vert.world = a_geo->world * local;
                }
                if (layout.hasUV) {
                    std::tie(vert.u, vert.v) = ReadUV(v, layout);
                }
                if (camera) {
                    camera->WorldPtToScreenPt3(vert.world, vert.sx, vert.sy, vert.sz, 1e-5f);
                }
                out.push_back(vert);
            }
            return out;
        }

        // Which texture a page shows (the black page: compare a tome that shows it with one that doesn't).
    }

    std::optional<std::pair<float, float>> Cursor()
    {
        auto* cursor = RE::MenuCursor::GetSingleton();
        if (!cursor) {
            return std::nullopt;
        }
        const auto& c = cursor->GetRuntimeData();
        if (c.screenWidthX <= 0 || c.screenWidthY <= 0) {
            return std::nullopt;
        }
        return std::pair{ c.cursorPosX / c.screenWidthX, c.cursorPosY / c.screenWidthY };
    }

    std::optional<PageHit> Pick(float a_x, float a_y)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return std::nullopt;
        }
        const auto menu = ui->GetMenu<RE::BookMenu>();
        auto*      camera = UICamera();
        if (!menu || !camera) {
            return std::nullopt;
        }
        auto* root = menu->GetRuntimeData().bookModel.get();
        auto* node = root ? root->AsNode() : nullptr;
        if (!node) {
            return std::nullopt;
        }
        // the text area the game measured (u0, u1, v0, v1), and the spine: the book root on screen
        const auto* box = reinterpret_cast<const float*>(reinterpret_cast<const std::uint8_t*>(menu.get()) + 0x98);
        float       spineX = 0.5f, ignoreY = 0, ignoreZ = 0;
        camera->WorldPtToScreenPt3(root->world.translate, spineX, ignoreY, ignoreZ, 1e-5f);

        const float px = a_x;

        // The cursor as a ray in the world, built by the game itself (NiCamera::WindowPointToRay, the same
        // call the console uses to pick a reference under the mouse). Hitting the posed page triangles with
        // that ray gives the exact point on the page: no screen-space approximation (interpolating the
        // texture across the projected triangle is not perspective-correct on a tilted, curved page).
        constexpr float kWindow = 16384.0f;  // any size works (it is divided back out): large keeps the precision
        RE::NiPoint3    rayOrigin, rayDir;
        if (!camera->WindowPointToRay(static_cast<std::int32_t>(a_x * kWindow), static_cast<std::int32_t>(a_y * kWindow), rayOrigin, rayDir, kWindow, kWindow)) {
            return std::nullopt;
        }

        std::optional<PageHit> best;
        float                  bestDepth = 1e30f;
        for (auto& child : node->GetChildren()) {
            auto* geo = child ? child->AsGeometry() : nullptr;
            if (!geo || !std::string_view(geo->name.c_str()).starts_with("Base Page")) {
                continue;
            }
            std::string                info;
            std::vector<std::uint16_t> tris;
            const auto                 verts = PosedVertices(geo, info, &tris);
            if (verts.empty() || tris.size() < 3) {
                continue;
            }
            float uMin = 1e30f, uMax = -1e30f;
            for (const auto& v : verts) {
                uMin = std::min(uMin, v.u);
                uMax = std::max(uMax, v.u);
            }
            const float base = std::floor(uMin + 0.05f);  // the page meshes use u 0..1, 1..2, 2..3
            for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
                if (tris[t] >= verts.size() || tris[t + 1] >= verts.size() || tris[t + 2] >= verts.size()) {
                    continue;
                }
                const auto& A = verts[tris[t]];
                const auto& B = verts[tris[t + 1]];
                const auto& C = verts[tris[t + 2]];
                // the readable side: u grows to the right and v downwards on screen
                // (u = a*x + b*y + c over the projected triangle: a = du/dx; same for v with dv/dy)
                const float det = (B.sy - C.sy) * (A.sx - C.sx) + (C.sx - B.sx) * (A.sy - C.sy);
                if (std::abs(det) < 1e-12f) {
                    continue;
                }
                const float dudx = ((A.u - C.u) * (B.sy - C.sy) - (B.u - C.u) * (A.sy - C.sy)) / det;
                const float dvdy = ((A.v - C.v) * (C.sx - B.sx) - (B.v - C.v) * (C.sx - A.sx)) / det;
                if (dudx <= 0 || dvdy >= 0) {
                    continue;
                }
                // the ray against the triangle in the world (Moller-Trumbore): wb, wc are the exact weights of B and C
                const RE::NiPoint3 e1 = Sub(B.world, A.world);
                const RE::NiPoint3 e2 = Sub(C.world, A.world);
                const RE::NiPoint3 pv = Cross(rayDir, e2);
                const float        d3 = Dot(e1, pv);
                if (std::abs(d3) < 1e-12f) {
                    continue;  // the ray runs along the triangle
                }
                const float        inv = 1.0f / d3;
                const RE::NiPoint3 tv = Sub(rayOrigin, A.world);
                const float        wb = Dot(tv, pv) * inv;
                if (wb < -1e-4f || wb > 1.0f + 1e-4f) {
                    continue;
                }
                const RE::NiPoint3 qv = Cross(tv, e1);
                const float        wc = Dot(rayDir, qv) * inv;
                if (wc < -1e-4f || wb + wc > 1.0f + 1e-4f) {
                    continue;
                }
                const float wa = 1.0f - wb - wc;
                const float depth = Dot(e2, qv) * inv;  // distance along the ray
                if (depth <= 0.0f || depth >= bestDepth) {
                    continue;
                }
                bestDepth = depth;
                PageHit hit;
                hit.u = wa * A.u + wb * B.u + wc * C.u - base;
                hit.v = wa * A.v + wb * B.v + wc * C.v;
                hit.side = px < spineX ? 0 : 1;
                hit.inText = hit.u >= box[0] && hit.u <= box[1] && hit.v >= box[2] && hit.v <= box[3];
                // the game draws the text field into that box of the page (not over the whole render target)
                hit.fx = box[1] > box[0] ? (hit.u - box[0]) / (box[1] - box[0]) : hit.u;
                hit.fy = box[3] > box[2] ? (hit.v - box[2]) / (box[3] - box[2]) : hit.v;
                best = hit;
            }
        }
        return best;
    }
}
