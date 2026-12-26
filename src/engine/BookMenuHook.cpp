#include "engine/Addons.h"
#include "engine/BookMenuHook.h"


#include "Settings.h"
#include "engine/BookAnimations.h"
#include "engine/BookMouse.h"
#include "engine/BookSession.h"
#include "engine/FillSession.h"

#include <array>

namespace engine::BookMenuHook
{
    namespace
    {
        using Result = RE::UI_MESSAGE_RESULTS;
        using Type = RE::UI_MESSAGE_TYPE;

        // each page's own image while it is covered, to put back; forgotten whenever a book opens (a new
        // book model may sit where the last one was: nothing of it is kept between books)
        std::array<std::optional<std::int32_t>, 4> g_pageOwn;

        void ForgetPages() { g_pageOwn = {}; }


        const char* UserEventName(const RE::UIMessage& a_msg)
        {
            const auto* data = static_cast<const RE::BSUIMessageData*>(a_msg.data);
            return data && data->fixedStr.c_str() ? data->fixedStr.c_str() : "";
        }

        struct ProcessMessage
        {
            static Result Thunk(RE::BookMenu* a_this, RE::UIMessage& a_msg)
            {
                auto&      session = BookSession::Get();
                const auto type = *a_msg.type;

                switch (type) {
                case Type::kShow:
                    {
                        ForgetPages();
                        const auto result = _original(a_this, a_msg);
                        BookMouse::OnMenuShow(a_this);
                        return result;
                    }

                case Type::kHide:
                case Type::kForceHide:
                    // the first kHide starts the book's closing (the note swings away meanwhile); the
                    // last one (closeMenu set) or a forced one removes the menu and the note with it
                    if (type == Type::kForceHide || a_this->GetRuntimeData().closeMenu) {
                        Addons::OnMenuGone();
                    }
                    if (session.IsOpen()) {
                        Addons::OnBookClosing();  // while the book can still redraw its pages
                    }
                    session.OnMenuClose();
                    Addons::OnBookClosed();
                    BookAnimations::Clear();
                    BookMouse::OnMenuHide(a_this);
                    break;

                case Type::kUserEvent:
                    // an add-on reads the keys itself (its text field has focus...): the menu sees none
                    if (Addons::KeyCaptured()) {
                        if (Settings::Get().debug) {
                            logger::info("user event '{}' kept for an add-on", UserEventName(a_msg));
                        }
                        return Result::kHandled;
                    }
                    // our own page turns (caret moved to a page that is not on screen) go through
                    if (a_msg.data && session.ConsumeOwnTurnEvent(static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr)) {
                        break;
                    }
                    // an add-on has the wheel (a drawing tool's brush size): its turns are not page turns
                    if (Addons::WheelCaptured() && BookMouse::FromWheel()) {
                        if (Settings::Get().debug) {
                            logger::info("user event '{}' from the wheel: kept for an add-on", UserEventName(a_msg));
                        }
                        return Result::kHandled;
                    }
                    // a click for the book notes turns no page (the game maps the mouse buttons to Prev/NextPage)
                    if (const auto* events = RE::UserEvents::GetSingleton(); events && a_msg.data && BookMouse::FromNotesPress()) {
                        const auto& name = static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr;
                        if (name == events->prevPage || name == events->nextPage || name == events->leftEquip || name == events->rightEquip) {
                            return Result::kHandled;
                        }
                    }
                    // the game's mouse page turns: the mouse is ours (clicks write; pages turn with the keys).
                    // The mouse buttons come as LeftEquip / RightEquip or as PrevPage / NextPage
                    // (depending on the control map), so all four are dropped right after our press.
                    if (const auto* events = RE::UserEvents::GetSingleton(); events && a_msg.data && BookMouse::FromOurPress()) {
                        const auto& name = static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr;
                        if (name == events->leftEquip || name == events->rightEquip || name == events->prevPage || name == events->nextPage) {
                            if (Settings::Get().debug) {
                                logger::info("user event '{}' after a click: no page turn", name.c_str());
                            }
                            return Result::kHandled;
                        }
                    }
                    if (FillSession::IsActive() && !session.IsCapturingInput()) {
                        // a puzzle page: keys go to its blanks; Esc (Cancel) still closes the book
                        const auto* events = RE::UserEvents::GetSingleton();
                        if (!events || !a_msg.data || static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr != events->cancel) {
                            return Result::kHandled;
                        }
                        break;
                    }
                    if (session.IsCapturingInput()) {
                        if (Settings::Get().debug) {
                            logger::info("swallowed user event '{}'", UserEventName(a_msg));
                        }
                        // Esc/Tab map to Cancel in menus: leave edit mode instead of closing.
                        if (const auto* events = RE::UserEvents::GetSingleton();
                            events && session.IsWriting() && a_msg.data &&
                            static_cast<const RE::BSUIMessageData*>(a_msg.data)->fixedStr == events->cancel) {
                            session.StopWriting();
                        }
                        return Result::kHandled;
                    }
                    break;

                case Type::kScaleformEvent:
                    {
                        // an add-on's interface on the menu (API v9) gets the mouse, also while writing:
                        // every move (its hover states), presses and the wheel over it
                        const auto* data = static_cast<const RE::BSUIScaleformData*>(a_msg.data);
                        const auto* event = data ? data->scaleformEvent : nullptr;
                        using EventType = RE::GFxEvent::EventType;
                        const auto kind = event ? event->type.get() : EventType::kNone;
                        const bool mouse = kind == EventType::kMouseMove || kind == EventType::kMouseDown || kind == EventType::kMouseUp ||
                                           kind == EventType::kMouseWheel;
                        if (mouse && (kind == EventType::kMouseMove || Addons::OverOverlay())) {
                            break;
                        }
                        if (kind == EventType::kMouseWheel && Addons::WheelCaptured()) {
                            return Result::kHandled;  // the wheel is an add-on's
                        }
                        if (!mouse && Addons::KeyCaptured()) {
                            return Result::kHandled;
                        }
                    }
                    // Keyboard reaches the edit field through our input sink, never through the menu.
                    if (session.IsCapturingInput() || FillSession::IsActive()) {
                        return Result::kHandled;
                    }
                    break;

                default:
                    break;
                }
                return _original(a_this, a_msg);
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        // Called every frame while the book is open: lets the session retry things that must wait
        // for the page-turn animation (turning several spreads in a row).
        struct AdvanceMovie
        {
            static void Thunk(RE::BookMenu* a_this, float a_interval, std::uint32_t a_currentTime)
            {
                _original(a_this, a_interval, a_currentTime);
                BookSession::Get().Tick();
                Addons::OnFrame(a_interval);
                BookMouse::KeepCursor(a_this);
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };

        // A book page that shows what a note on it shows has its own paper instead of its page image
        // (put back once the note has left):
        // - the right page (0x6A, 'Base Page2') under a note laid by ShowPageNote: the note shows that
        //   image, so what is drawn there (another mod's picture) appears on the note only;
        // - the page whose image is a spare slot holding a note's text or a codex (BookNotes): hidden
        //   between turns, but the closing book flips it into view while the note swings away.
        void PagesUnderNotes(RE::BookMenu* a_menu)
        {
            auto& data = a_menu->GetRuntimeData();
            auto* model = data.bookModel.get();
            if (!model) {
                return;
            }
            for (int i = 0; i < 4; ++i) {
                // looked up every frame: no pointer into the model is kept
                auto* found = model->GetObjectByName(RE::BSFixedString(std::format("Base Page{}", i + 1)));
                auto* geometry = found ? found->AsGeometry() : nullptr;
                auto* shader = geometry ? geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
                auto* base = shader ? shader->GetBaseMaterial() : nullptr;
                if (!base || base->GetType() != RE::BSShaderMaterial::Type::kLighting) {
                    continue;
                }
                auto&      own = g_pageOwn[i];
                auto*      material = static_cast<RE::BSLightingShaderMaterialBase*>(base);
                const auto image = own.value_or(material->diffuseRenderTargetSourceIndex);
                const bool covered = Addons::CoversPage(i, image, static_cast<int>(data.numRenderTargets));
                if (covered) {
                    if (!own) {
                        own = material->diffuseRenderTargetSourceIndex;
                    }
                    material->diffuseRenderTargetSourceIndex = -1;
                } else if (own) {
                    material->diffuseRenderTargetSourceIndex = *own;
                    own.reset();
                }
            }
        }

        struct PreDisplay
        {
            static void Thunk(RE::BookMenu* a_this)
            {
                PagesUnderNotes(a_this);
                // reading or writing animation (OAR), until the book starts closing
                if (!a_this->GetRuntimeData().closeMenu) {
                    BookAnimations::Update(BookSession::Get().IsWriting());
                }
                // a note read: once it has finished opening, its pose is what a laid-down note takes
                static RE::NiAVObject* seen = nullptr;
                static int             frames = 0;
                auto&                  data = a_this->GetRuntimeData();
                if (data.bookModel.get() != seen) {
                    seen = data.bookModel.get();
                    frames = 0;
                }
                // (again later: on a fast machine 150 frames may come before the unfolding ends)
                if (seen && data.isNote && !data.closeMenu) {
                    ++frames;
                    if (frames == 150 || frames == 400 || frames == 900) {
                        Addons::OnNoteRead(seen);
                    }
                }
                _original(a_this);
            }

            static inline REL::Relocation<decltype(Thunk)> _original;
        };
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BookMenu[0] };
        ProcessMessage::_original = vtbl.write_vfunc(0x4, ProcessMessage::Thunk);
        AdvanceMovie::_original = vtbl.write_vfunc(0x5, AdvanceMovie::Thunk);
        PreDisplay::_original = vtbl.write_vfunc(0x7, PreDisplay::Thunk);
        logger::info("Hooked BookMenu::ProcessMessage, AdvanceMovie and PreDisplay");
    }
}
