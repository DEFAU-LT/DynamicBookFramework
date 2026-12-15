#include "engine/NoteOverlay.h"

#include "Settings.h"
#include "engine/PageDiagnostics.h"
#include "engine/Flash.h"

#include <fstream>
#include <optional>
#include <sstream>
#include <utility>

namespace engine::NoteOverlay
{
    namespace
    {
        // One note model on the book.
        struct Sheet
        {
            RE::NiPointer<RE::NiNode>         note;
            RE::NiNode*                       parent{ nullptr };
            float                             t{ 0.0f };       // 0 away, 1 lying on the page
            int                               dir{ 0 };        // +1 coming, -1 going
            float                             radius{ 1.0f };  // the model's own bounding radius (scale 1)
            RE::NiPoint3                      centre;          // the middle of the model, from its origin (scale 1)
            Side                              side{ Side::kRight };
            int                               paper{ kRightPageImage };
            std::string                       model;
            RE::BSLightingShaderMaterialBase* material{ nullptr };  // our copy of its paper (owned by the shader)
            bool                              ownImage{ false };    // its paper shows its own page image, not the right page's
            float                             lift{ 0.0f };         // toward the camera: over the sheet under it
        };
        Sheet                 g_top;    // the note up (or leaving)
        std::optional<Sheet>  g_under;  // the note it is laid over, lying still until it has landed
        std::function<void()> g_onUnderGone;
        std::optional<int>    g_pictureToHide;  // HidePictureWhenGone
        float                 Lift() { return Settings::Get().noteBrowseLift; }  // how far the sheet on top lies over the one under it

        struct Bone
        {
            RE::NiMatrix3 rotate;
            RE::NiPoint3  translate;
            float         scale{ 1.0f };
            bool          hidden{ false };  // the open note may hide its folded shape (and show another)

            [[nodiscard]] bool Same(const Bone& a_other) const
            {
                for (int i = 0; i < 3; ++i) {
                    for (int j = 0; j < 3; ++j) {
                        if (std::abs(rotate.entry[i][j] - a_other.rotate.entry[i][j]) > 1e-4f) {
                            return false;
                        }
                    }
                }
                return std::abs(translate.x - a_other.translate.x) < 1e-3f && std::abs(translate.y - a_other.translate.y) < 1e-3f &&
                       std::abs(translate.z - a_other.translate.z) < 1e-3f && std::abs(scale - a_other.scale) < 1e-4f && hidden == a_other.hidden;
            }
        };
        std::unordered_map<std::string, Bone> g_pose;  // the open note, by node name
        bool                                  g_poseLoaded{ false };
        constexpr auto                        kPoseFile = "Data/SKSE/Plugins/DynamicBookFramework_NotePose.txt";

        // every part of the model: nodes and shapes
        void Walk(RE::NiAVObject* a_object, const std::function<void(RE::NiAVObject*)>& a_visit)
        {
            if (!a_object) {
                return;
            }
            a_visit(a_object);
            if (auto* node = a_object->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    Walk(child.get(), a_visit);
                }
            }
        }

        void LoadPose()
        {
            if (std::exchange(g_poseLoaded, true)) {
                return;
            }
            std::ifstream in(kPoseFile);
            std::string   line;
            while (std::getline(in, line)) {
                const auto bar = line.find('|');
                if (bar == std::string::npos) {
                    continue;
                }
                Bone               bone;
                std::istringstream values(line.substr(bar + 1));
                for (auto& row : bone.rotate.entry) {
                    for (auto& value : row) {
                        values >> value;
                    }
                }
                int hidden = 0;
                values >> bone.translate.x >> bone.translate.y >> bone.translate.z >> bone.scale >> hidden;
                bone.hidden = hidden != 0;
                if (values) {
                    g_pose[line.substr(0, bar)] = bone;
                }
            }
            if (!g_pose.empty()) {
                logger::info("Page note: open pose of {} bones read", g_pose.size());
            }
        }

        void ApplyPose(RE::NiNode* a_note, bool a_log = true)
        {
            LoadPose();
            int applied = 0;
            Walk(a_note, [&](RE::NiAVObject* a_part) {
                if (a_part == a_note || !a_part->name.c_str()) {
                    return;
                }
                if (const auto it = g_pose.find(a_part->name.c_str()); it != g_pose.end()) {
                    a_part->local.rotate = it->second.rotate;
                    a_part->local.translate = it->second.translate;
                    a_part->local.scale = it->second.scale;
                    a_part->SetAppCulled(it->second.hidden);
                    ++applied;
                }
            });
            if (a_log && Settings::Get().debug) {
                logger::info("Page note: open pose applied to {} bones{}", applied, g_pose.empty() ? " (none recorded yet: read a note once)" : "");
            }
        }

        // The clone carries the note's own animation (its fold/unfold controllers): left running, it
        // folds the parts back. Removed, so the open pose stays.
        void StopAnimations(RE::NiNode* a_note)
        {
            int removed = 0;
            Walk(a_note, [&](RE::NiAVObject* a_part) {
                for (int guard = 0; guard < 16; ++guard) {
                    auto* controller = a_part->GetControllers();
                    if (!controller) {
                        break;
                    }
                    a_part->RemoveController(controller);
                    ++removed;
                }
            });
            if (Settings::Get().debug) {
                logger::info("Page note: {} animation controllers removed", removed);
            }
        }

        float SlideSeconds() { return std::max(0.1f, Settings::Get().noteSlideSeconds); }
        float CloseSeconds() { return std::max(0.1f, Settings::Get().noteCloseSeconds); }  // leaving with the closing book
        bool  g_closing{ false };
        constexpr float kDegrees = 3.14159265f / 180.0f;

        // The right page, measured in the book menu (scene dump, every vanilla tome alike):
        // corners relative to the book model's world position, in world units. The left page is its
        // mirror about the spine (x of the right page's inner edge).
        const RE::NiPoint3 kPageTopLeft{ 0.39f, -3.45f, 10.22f };
        const RE::NiPoint3 kPageTopRight{ -16.27f, -3.50f, 10.38f };
        const RE::NiPoint3 kPageBottomRight{ -16.12f, 5.80f, -9.54f };
        const RE::NiPoint3 kPageBottomLeft{ 0.39f, 5.80f, -9.58f };

        RE::NiMatrix3 RotationX(float a_radians)
        {
            RE::NiMatrix3 m;
            const float   c = std::cos(a_radians), s = std::sin(a_radians);
            m.entry[0][0] = 1; m.entry[0][1] = 0; m.entry[0][2] = 0;
            m.entry[1][0] = 0; m.entry[1][1] = c; m.entry[1][2] = -s;
            m.entry[2][0] = 0; m.entry[2][1] = s; m.entry[2][2] = c;
            return m;
        }

        RE::NiMatrix3 RotationZ(float a_radians)  // about the vertical
        {
            RE::NiMatrix3 m;
            const float   c = std::cos(a_radians), s = std::sin(a_radians);
            m.entry[0][0] = c; m.entry[0][1] = -s; m.entry[0][2] = 0;
            m.entry[1][0] = s; m.entry[1][1] = c; m.entry[1][2] = 0;
            m.entry[2][0] = 0; m.entry[2][1] = 0; m.entry[2][2] = 1;
            return m;
        }

        RE::NiMatrix3 RotationY(float a_radians)  // about the page's normal (the camera axis)
        {
            RE::NiMatrix3 m;
            const float   c = std::cos(a_radians), s = std::sin(a_radians);
            m.entry[0][0] = c; m.entry[0][1] = 0; m.entry[0][2] = s;
            m.entry[1][0] = 0; m.entry[1][1] = 1; m.entry[1][2] = 0;
            m.entry[2][0] = -s; m.entry[2][1] = 0; m.entry[2][2] = c;
            return m;
        }

        RE::NiMatrix3 Multiply(const RE::NiMatrix3& a, const RE::NiMatrix3& b)
        {
            RE::NiMatrix3 r;
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    r.entry[i][j] = a.entry[i][0] * b.entry[0][j] + a.entry[i][1] * b.entry[1][j] + a.entry[i][2] * b.entry[2][j];
                }
            }
            return r;
        }

        RE::NiMatrix3 Transpose(const RE::NiMatrix3& a)
        {
            RE::NiMatrix3 r;
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    r.entry[i][j] = a.entry[j][i];
                }
            }
            return r;
        }

        RE::NiPoint3 Apply(const RE::NiMatrix3& m, const RE::NiPoint3& v)
        {
            return { m.entry[0][0] * v.x + m.entry[0][1] * v.y + m.entry[0][2] * v.z, m.entry[1][0] * v.x + m.entry[1][1] * v.y + m.entry[1][2] * v.z,
                m.entry[2][0] * v.x + m.entry[2][1] * v.y + m.entry[2][2] * v.z };
        }

        // Where the note lies at progress a_t (1: on the page), in the book model's local space. The
        // note keeps the orientation it has when read (the book's own), tilted back like the page and
        // turned a little, sized to the page; away, it sits lower and nearer the camera.
        void Place(Sheet& a_sheet)
        {
            if (!a_sheet.note || !a_sheet.parent) {
                return;
            }
            const float a_t = a_sheet.t;
            const auto& s = Settings::Get();
            const float e = a_t * a_t * (3.0f - 2.0f * a_t);  // ease in and out
            // the path: hidden behind the book, swung round its right side, laid in front. theta runs
            // from half a turn (behind) to 0 (on the page); the note turns with it.
            const float theta = 3.14159265f * (1.0f - e);
            constexpr float kSwingOut = 24.0f;   // how far right of the page it passes
            constexpr float kSwingBack = 34.0f;  // how far behind the book it starts
            const bool      left = a_sheet.side == Side::kLeft;
            const float     mirror = left ? -1.0f : 1.0f;  // the left page: x mirrored about the spine

            RE::NiPoint3 centre{ (kPageTopLeft.x + kPageTopRight.x + kPageBottomRight.x + kPageBottomLeft.x) / 4.0f,
                (kPageTopLeft.y + kPageTopRight.y + kPageBottomRight.y + kPageBottomLeft.y) / 4.0f,
                (kPageTopLeft.z + kPageTopRight.z + kPageBottomRight.z + kPageBottomLeft.z) / 4.0f };
            if (left) {
                centre.x = 2.0f * kPageTopLeft.x - centre.x;
            }
            const auto& offset = left ? s.noteLeftOffset : s.noteOffset;  // each side its own fine-tuning
            centre.x += mirror * (offset[0] - kSwingOut * std::sin(theta));  // right is -x; the left side swings out left
            centre.y += offset[1] + a_sheet.lift - kSwingBack * (1.0f - std::cos(theta)) * 0.5f;  // behind is -y
            centre.z += offset[2];
            const float pageHalfDiagonal = 0.5f * std::sqrt((kPageTopLeft.x - kPageBottomRight.x) * (kPageTopLeft.x - kPageBottomRight.x) +
                                                            (kPageTopLeft.y - kPageBottomRight.y) * (kPageTopLeft.y - kPageBottomRight.y) +
                                                            (kPageTopLeft.z - kPageBottomRight.z) * (kPageTopLeft.z - kPageBottomRight.z));
            const float worldScale = 0.92f * pageHalfDiagonal / std::max(a_sheet.radius, 0.001f) * s.noteScale;

            // the page was measured with the book at scale 1: in the book's own space (rotation undone),
            // which grows with the book (tomes open at different sizes)
            const auto& parentWorld = a_sheet.parent->world;
            const auto  toLocal = Transpose(parentWorld.rotate);
            // tilt about the world's left-right axis, turn about the page's normal
            // (+angle about X takes the top away from the camera, like the page)
            const auto worldTurn = Multiply(RotationZ(mirror * theta), Multiply(RotationX(s.noteTilt * kDegrees * e), RotationY(mirror * s.noteTurn * kDegrees)));
            const auto rotate = Multiply(toLocal, Multiply(worldTurn, parentWorld.rotate));
            auto* note = a_sheet.note.get();
            note->local.rotate = rotate;
            note->local.scale = worldScale;
            // the model's middle (not its origin) goes to the page's middle
            const auto middle = Apply(rotate, RE::NiPoint3{ a_sheet.centre.x * worldScale, a_sheet.centre.y * worldScale, a_sheet.centre.z * worldScale });
            const auto target = Apply(toLocal, centre);
            note->local.translate = RE::NiPoint3{ target.x - middle.x, target.y - middle.y, target.z - middle.z };
            RE::NiUpdateData data;
            note->Update(data);
        }

        // The note's paper shows a page image (0x69 + slot, as the book menu points a page at its
        // image): the right page's (0x6A: whatever is drawn there, the codex picture, its letters, is on
        // the note) or a spare slot's (BookNotes: the note's own text). A copy of its material, so the
        // note read elsewhere keeps its own.
        bool ShowPageImage(Sheet& a_sheet, RE::NiNode* a_note, int a_paper)
        {
            auto* part = a_note->GetObjectByName(RE::BSFixedString("Base Page1"));
            auto* geometry = part ? part->AsGeometry() : nullptr;
            auto* shader = geometry ? geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
            auto* material = shader ? shader->GetBaseMaterial() : nullptr;
            if (!material || material->GetType() != RE::BSShaderMaterial::Type::kLighting) {
                logger::warn("Page note: the model has no 'Base Page1' paper");
                return false;
            }
            auto* copy = static_cast<RE::BSLightingShaderMaterialBase*>(material->Create());
            if (!copy) {
                return false;
            }
            copy->CopyMembers(material);
            shader->SetMaterial(copy, true);
            copy->~BSLightingShaderMaterialBase();
            RE::free(copy);
            auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(shader->GetBaseMaterial());
            own->diffuseRenderTargetSourceIndex = a_paper;
            a_sheet.material = own;
            // The page image is the book's whole paper texture (page on the left, page edges on the
            // right), the right page drawn where the book's page text sits (u 0.033..0.699, v 0.028..0.949
            // for every vanilla tome); the note's paper covers u 0.107..0.949, v 0.042..0.935 of its own
            // texture. Mapped onto the book's page box, so the note shows the page, not the edges.
            constexpr float kBookU0 = 0.033f, kBookU1 = 0.699f, kBookV0 = 0.028f, kBookV1 = 0.949f;
            constexpr float kNoteU0 = 0.107f, kNoteU1 = 0.949f, kNoteV0 = 0.042f, kNoteV1 = 0.935f;
            const float     su = (kBookU1 - kBookU0) / (kNoteU1 - kNoteU0);
            const float     sv = (kBookV1 - kBookV0) / (kNoteV1 - kNoteV0);
            for (int i = 0; i < 2; ++i) {
                own->texCoordScale[i] = RE::NiPoint2{ su, sv };
                own->texCoordOffset[i] = RE::NiPoint2{ kBookU0 - kNoteU0 * su, kBookV0 - kNoteV0 * sv };
            }
            if (Settings::Get().debug) {
                logger::info("Page note: its paper shows page image {:X} (material {:X} -> {:X})", a_paper, reinterpret_cast<std::uintptr_t>(material),
                    reinterpret_cast<std::uintptr_t>(own));
            }
            return true;
        }
    }

    namespace
    {
        RE::NiNode* BookNode()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return nullptr;
            }
            const auto menu = ui->GetMenu<RE::BookMenu>();
            return menu && menu->GetRuntimeData().bookModel ? menu->GetRuntimeData().bookModel->AsNode() : nullptr;
        }

        void Detach(Sheet& a_sheet)
        {
            if (a_sheet.parent && a_sheet.note) {
                a_sheet.parent->DetachChild(a_sheet.note.get());
            }
            a_sheet = Sheet{};
        }

    }

    // the sheet under goes at once (the one on top has landed, or leaves)
    void DropUnder()
    {
        if (!g_under) {
            return;
        }
        Detach(*g_under);
        g_under.reset();
        if (g_onUnderGone) {
            g_onUnderGone();
        }
    }

    namespace
    {
        // A copy of a_model attached under the book, away (t 0), coming.
        bool Load(Sheet& a_sheet, RE::NiNode* a_book, std::string_view a_model, Side a_side, int a_paper, bool a_ownImage)
        {
            RE::NiPointer<RE::NiNode>         loaded;
            const std::string                 path(a_model);
            RE::BSModelDB::DBTraits::ArgsType args;
            if (RE::BSModelDB::Demand(path.c_str(), loaded, args) != RE::BSResource::ErrorCode::kNone || !loaded) {
                logger::warn("Page note: model '{}' not loaded", path);
                return false;
            }
            auto* clone = loaded->Clone();
            auto* note = clone ? clone->AsNode() : nullptr;
            if (!note) {
                return false;
            }
            a_sheet = Sheet{};
            a_sheet.note = RE::NiPointer<RE::NiNode>(note);
            a_sheet.model = path;
            a_sheet.parent = a_book;
            a_sheet.side = a_side;
            a_sheet.paper = a_paper;
            a_sheet.ownImage = a_ownImage;
            ShowPageImage(a_sheet, note, a_paper);
            StopAnimations(note);
            ApplyPose(note);
            note->local.rotate = RotationX(0.0f);  // identity: measure the model as built
            note->local.translate = RE::NiPoint3{ 0.0f, 0.0f, 0.0f };
            note->local.scale = 1.0f;
            RE::NiUpdateData data;
            note->Update(data);
            a_sheet.radius = note->worldBound.radius > 0.01f ? note->worldBound.radius : 10.0f;
            a_sheet.centre = note->worldBound.center;
            a_book->AttachChild(note, true);
            a_sheet.t = 0.0f;
            a_sheet.dir = 1;
            Place(a_sheet);
            PageDiagnostics::ArmSoon();  // bDebug: record the pages with the note on them
            if (Settings::Get().debug) {
                logger::info("Page note: '{}' laid on the page (model radius {:.2f}); book at ({:.2f},{:.2f},{:.2f}) scale {:.3f}, note at ({:.2f},{:.2f},{:.2f}) scale {:.3f}",
                    path, a_sheet.radius, a_book->world.translate.x, a_book->world.translate.y, a_book->world.translate.z, a_book->world.scale,
                    note->world.translate.x, note->world.translate.y, note->world.translate.z, note->world.scale);
            }
            return true;
        }
    }

    bool Show(std::string_view a_model, Side a_side, int a_paper, bool a_ownImage)
    {
        auto* book = BookNode();
        if (!book) {
            return false;
        }
        g_pictureToHide.reset();  // coming back: its picture stays
        DropUnder();
        g_closing = false;
        if (g_top.note && g_top.parent == book && g_top.model == a_model) {
            g_top.side = a_side;  // already there (or leaving): back on the page, maybe the other one
            if (g_top.paper != a_paper && g_top.material) {
                g_top.material->diffuseRenderTargetSourceIndex = a_paper;
            }
            g_top.paper = a_paper;
            g_top.ownImage = a_ownImage;
            g_top.dir = 1;
            return true;
        }
        if (g_top.note && g_top.parent == book) {
            Detach(g_top);  // another model in its place: the one there goes at once
        }
        g_top = Sheet{};  // one left from an earlier book went with that book's model
        return Load(g_top, book, a_model, a_side, a_paper, a_ownImage);
    }

    bool ShowOnTop(std::string_view a_model, Side a_side, int a_paper)
    {
        auto* book = BookNode();
        if (!book) {
            return false;
        }
        if (!g_top.note || g_top.parent != book || g_top.dir < 0) {
            return Show(a_model, a_side, a_paper, true);  // nothing lying there to lay it over
        }
        g_pictureToHide.reset();
        DropUnder();  // a third one: the bottom one goes
        g_under = std::move(g_top);
        g_top = Sheet{};
        if (!Load(g_top, book, a_model, a_side, a_paper, true)) {
            g_top = std::move(*g_under);  // stays as it was
            g_under.reset();
            return false;
        }
        g_top.lift = Lift();
        Place(g_top);
        return true;
    }

    void SetOnUnderGone(std::function<void()> a_callback) { g_onUnderGone = std::move(a_callback); }

    bool ShowsOwnImage(std::int32_t a_image)
    {
        const auto shows = [a_image](const Sheet& a_sheet) { return a_sheet.note && a_sheet.ownImage && a_sheet.paper == a_image; };
        return shows(g_top) || (g_under && shows(*g_under));
    }

    bool Hide(bool a_quick)
    {
        DropUnder();
        if (!g_top.note) {
            return false;
        }
        g_top.dir = -1;
        g_closing = a_quick;
        return true;
    }

    bool IsShown() { return g_top.note && g_top.dir >= 0; }

    bool IsSettling() { return (g_top.note && g_top.dir > 0) || (g_under && g_under->note); }

    bool IsPresent() { return static_cast<bool>(g_top.note); }

    bool CoversRightPageImage() { return g_top.note && !g_top.ownImage && g_top.paper == kRightPageImage; }

    void HidePictureWhenGone(int a_slot)
    {
        // two different pictures waiting: hide them all
        g_pictureToHide = g_pictureToHide && *g_pictureToHide != a_slot ? -1 : a_slot;
    }

    void Tick(float a_seconds)
    {
        if (g_under && g_under->note && g_under->parent) {
            if (g_under->dir > 0) {
                g_under->t = std::min(1.0f, g_under->t + a_seconds / SlideSeconds());  // still landing
            }
            ApplyPose(g_under->note.get(), false);
            Place(*g_under);
        }
        if (!g_top.note || !g_top.parent) {
            return;
        }
        if (g_top.dir != 0) {
            g_top.t = std::clamp(g_top.t + g_top.dir * a_seconds / (g_closing ? CloseSeconds() : SlideSeconds()), 0.0f, 1.0f);
            if (g_top.t >= 1.0f && g_top.dir > 0) {
                g_top.dir = 0;
                DropUnder();  // landed on it: the one under is covered
            }
            if (g_top.t <= 0.0f && g_top.dir < 0) {
                Detach(g_top);
                if (const auto slot = std::exchange(g_pictureToHide, std::nullopt)) {
                    if (auto* movie = Flash::BookMovie()) {
                        Flash::HidePicture(movie, *slot);
                    }
                }
                return;
            }
        }
        // settles onto the page once nothing is under it
        const float lift = g_under ? Lift() : 0.0f;
        const float step = a_seconds * std::max(Lift(), 0.1f) / 0.2f;  // settles in a fifth of a second
        g_top.lift += std::clamp(lift - g_top.lift, -step, step);
        ApplyPose(g_top.note.get(), false);  // every frame: nothing folds it back
        Place(g_top);                        // every frame: the fine-tuning settings apply live
    }

    void CapturePose(RE::NiAVObject* a_note)
    {
        std::unordered_map<std::string, Bone> pose;
        std::string list;
        Walk(a_note, [&](RE::NiAVObject* a_part) {
            if (a_part != a_note && a_part->name.c_str() && *a_part->name.c_str()) {
                pose[a_part->name.c_str()] = { a_part->local.rotate, a_part->local.translate, a_part->local.scale, a_part->GetAppCulled() };
                list += std::format(" {}{}", a_part->name.c_str(), a_part->GetAppCulled() ? "(hidden)" : "");
            }
        });
        if (pose.empty()) {
            return;
        }
        if (pose.size() == g_pose.size() && std::ranges::all_of(pose, [](const auto& a_entry) {
                const auto it = g_pose.find(a_entry.first);
                return it != g_pose.end() && it->second.Same(a_entry.second);
            })) {
            return;  // nothing moved since the last capture
        }
        g_pose = std::move(pose);
        g_poseLoaded = true;
        std::ofstream out(kPoseFile, std::ios::trunc);
        for (const auto& [name, bone] : g_pose) {
            out << name << '|';
            for (const auto& row : bone.rotate.entry) {
                for (const auto value : row) {
                    out << value << ' ';
                }
            }
            out << bone.translate.x << ' ' << bone.translate.y << ' ' << bone.translate.z << ' ' << bone.scale << ' ' << (bone.hidden ? 1 : 0) << '\n';
        }
        logger::info("Page note: open pose of {} parts recorded:{}", g_pose.size(), list);
    }

    void Reset()
    {
        g_pictureToHide.reset();  // the book closed: its pictures go with it
        // not detached: the book model they hang from may be gone already (it takes them along)
        g_top = Sheet{};
        g_under.reset();
    }
}
