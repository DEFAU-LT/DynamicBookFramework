#include "engine/Addons.h"

#include "engine/BookScene.h"

namespace engine::Addons
{
    namespace
    {
        std::mutex                 g_lock;
        std::vector<IBookAddon*>   g_addons;
        std::atomic<IBookAddon*>   g_writer{ nullptr };  // the add-on whose edit is open

        std::mutex                 g_overlayLock;
        DBF_API::OverlayHitTest    g_overlayTest{ nullptr };
        void*                      g_overlayUser{ nullptr };
        std::atomic<bool>          g_keyCapture{ false };
        std::atomic<bool>          g_wheelCapture{ false };

        std::vector<IBookAddon*> All()
        {
            std::scoped_lock lock(g_lock);
            return g_addons;
        }
    }

    void Register(IBookAddon* a_addon)
    {
        if (!a_addon) {
            return;
        }
        std::scoped_lock lock(g_lock);
        if (std::ranges::find(g_addons, a_addon) == g_addons.end()) {
            g_addons.push_back(a_addon);
        }
    }

    void OnBookClosing()
    {
        for (auto* a : All()) {
            a->OnBookClosing();
        }
    }

    void OnBookClosed()
    {
        g_writer = nullptr;
        SetKeyCapture(false);
        SetWheelCapture(false);
        for (auto* a : All()) {
            a->OnBookClosed();
        }
    }

    void OnMenuGone()
    {
        for (auto* a : All()) {
            a->OnMenuGone();
        }
    }

    void OnClosingSwing()
    {
        for (auto* a : All()) {
            a->OnClosingSwing();
        }
    }

    void OnPageTurn()
    {
        for (auto* a : All()) {
            a->OnPageTurn();
        }
    }

    void OnFrame(float a_seconds)
    {
        for (auto* a : All()) {
            a->OnFrame(a_seconds);
        }
    }

    void OnNoteRead(RE::NiAVObject* a_note)
    {
        for (auto* a : All()) {
            a->OnNoteRead(a_note);
        }
    }

    bool OnMouse(bool a_right, bool a_shift)
    {
        for (auto* a : All()) {
            if (a->OnMouse(a_right, a_shift)) {
                return true;
            }
        }
        return false;
    }

    bool TakesClick()
    {
        for (auto* a : All()) {
            if (a->TakesClick()) {
                return true;
            }
        }
        return false;
    }

    bool TakesKey(RE::InputEvent* a_event)
    {
        for (auto* a : All()) {
            if (a->TakesKey(a_event)) {
                return true;
            }
        }
        return false;
    }

    std::optional<std::u16string> SlotText(std::size_t a_slot)
    {
        for (auto* a : All()) {
            if (auto text = a->SlotText(a_slot)) {
                return text;
            }
        }
        return std::nullopt;
    }

    bool CoversPage(int a_page, int a_image, int a_renderTargets)
    {
        for (auto* a : All()) {
            if (a->CoversPage(a_page, a_image, a_renderTargets)) {
                return true;
            }
        }
        return false;
    }

    bool WantsWriting()
    {
        for (auto* a : All()) {
            if (a->WantsWriting()) {
                return true;
            }
        }
        return false;
    }

    bool StartWriting()
    {
        for (auto* a : All()) {
            if (a->WantsWriting()) {
                if (a->StartWriting()) {
                    g_writer = a;
                    return true;
                }
                return false;  // it wanted it but has nothing to write on: the book's own writing does not start either
            }
        }
        return false;
    }

    void StopWriting()
    {
        if (auto* a = g_writer.exchange(nullptr)) {
            a->StopWriting();
        }
    }

    void OnOverflow()
    {
        if (auto* a = g_writer.load()) {
            a->OnOverflow();
        }
    }

    void RestoreDraft(const core::RichText& a_doc, std::size_t a_caret)
    {
        if (auto* a = g_writer.load()) {
            a->RestoreDraft(a_doc, a_caret);
        }
    }

    bool SetCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height, const DBF_API::PictureLayer* a_layers,
        std::int32_t a_layerCount, const DBF_API::PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
        std::uint32_t a_color, bool a_relevant)
    {
        for (auto* a : All()) {
            if (a->SetCodex(a_id, a_model, a_image, a_width, a_height, a_layers, a_layerCount, a_marks, a_count, a_fonts, a_fontCount, a_color,
                    a_relevant)) {
                return true;
            }
        }
        static std::once_flag once;
        std::call_once(once, [] { logger::info("Codex: no add-on browses codices (Side Notes is not installed)"); });
        return false;
    }

    void RemoveCodex(const char* a_id)
    {
        for (auto* a : All()) {
            a->RemoveCodex(a_id);
        }
    }

    bool IsWriting()
    {
        auto* a = g_writer.load();
        return a && a->IsWriting();
    }

    void SetOverlayHitTest(DBF_API::OverlayHitTest a_test, void* a_user)
    {
        std::scoped_lock lock(g_overlayLock);
        g_overlayTest = a_test;
        g_overlayUser = a_user;
        logger::info("Add-on interface hit test {}", a_test ? "set" : "removed");
    }

    bool HasOverlay()
    {
        std::scoped_lock lock(g_overlayLock);
        return g_overlayTest != nullptr;
    }

    bool OverOverlay()
    {
        DBF_API::OverlayHitTest test;
        void*                   user;
        {
            std::scoped_lock lock(g_overlayLock);
            test = g_overlayTest;
            user = g_overlayUser;
        }
        if (!test) {
            return false;
        }
        const auto cursor = BookScene::Cursor();
        return cursor && test(cursor->first, cursor->second, user);
    }

    void SetKeyCapture(bool a_capture)
    {
        if (g_keyCapture.exchange(a_capture) != a_capture) {
            logger::info("Keys {} an add-on", a_capture ? "go to" : "no longer go to");
        }
    }

    bool KeyCaptured() { return g_keyCapture.load(); }

    void SetWheelCapture(bool a_capture)
    {
        if (g_wheelCapture.exchange(a_capture) != a_capture) {
            logger::info("The mouse wheel {} an add-on", a_capture ? "goes to" : "no longer goes to");
        }
    }

    bool WheelCaptured() { return g_wheelCapture.load(); }
}
