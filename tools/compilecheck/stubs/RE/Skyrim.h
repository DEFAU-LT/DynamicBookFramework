#pragma once
// stand-in for RE/Skyrim.h (CommonLibSSE-NG v20): only what the plugin uses, same signatures.
#include <array>
#include <cstdint>
#include <string_view>

#include "REL/Relocation.h"

namespace RE
{
    using FormID = std::uint32_t;

    class BSFixedString
    {
    public:
        BSFixedString() = default;
        template <class T>
        BSFixedString(const T&) {}
        [[nodiscard]] const char* c_str() const;
        friend bool               operator==(const BSFixedString&, const BSFixedString&);
    };

    template <class T>
    class GPtr
    {
    public:
        T*       get() const;
        T*       operator->() const;
        explicit operator bool() const;
    };

    // ---------------------------------------------------------------- Scaleform
    struct GFxKey
    {
        enum Code : std::uint32_t
        {
            kVoidSymbol = 0,
            kBackspace = 8,
            kTab = 9,
            kReturn = 13,
            kShift = 16,
            kControl = 17,
            kEscape = 27,
            kEnd = 35,
            kHome = 36,
            kLeft = 37,
            kUp = 38,
            kRight = 39,
            kDown = 40,
            kDelete = 46
        };
    };

    struct GFxSpecialKeysState
    {
        std::uint8_t states{ 0 };
    };

    class GFxEvent
    {
    public:
        enum class EventType : std::uint32_t
        {
            kNone,
            kMouseMove,
            kMouseDown,
            kMouseUp,
            kMouseWheel,
            kKeyDown,
            kKeyUp,
            kSceneResize,
            kSetFocus,
            kKillFocus,
            kDoShowMouse,
            kDoHideMouse,
            kDoSetMouseCursor,
            kCharEvent,
            kIMEEvent
        };
        GFxEvent(EventType a_type = EventType::kNone);
        EventType type;
    };

    class GFxKeyEvent : public GFxEvent
    {
    public:
        GFxKeyEvent(EventType a_eventType = EventType::kNone, GFxKey::Code a_keyCode = GFxKey::kVoidSymbol, std::uint8_t a_asciiCode = 0,
            std::uint32_t a_wcharCode = 0, GFxSpecialKeysState a_specialKeyState = {}, std::uint8_t a_keyboardIndex = 0);
    };

    class GFxCharEvent : public GFxEvent
    {
    public:
        GFxCharEvent(EventType a_eventType, std::uint32_t a_wcharCode, std::uint8_t a_keyboardIndex = 0);
    };

    class GFxFunctionHandler;

    class GFxValue
    {
    public:
        GFxValue() = default;
        GFxValue(double);
        GFxValue(bool);
        void                        PushBack(const GFxValue&);
        void                        SetString(const char*);
        void                        SetNumber(double);
        void                        SetBoolean(bool);
        [[nodiscard]] bool          IsString() const;
        [[nodiscard]] bool          IsStringW() const;
        [[nodiscard]] bool          IsNumber() const;
        [[nodiscard]] bool          IsBool() const;
        [[nodiscard]] bool          IsArray() const;
        [[nodiscard]] const char*   GetString() const;
        [[nodiscard]] const wchar_t* GetStringW() const;
        [[nodiscard]] double        GetNumber() const;
        [[nodiscard]] bool          GetBool() const;
        [[nodiscard]] std::uint32_t GetArraySize() const;
        bool                        GetElement(std::uint32_t, GFxValue*) const;
        bool                        SetMember(const char*, const GFxValue&);
    };

    class GFxMovie
    {
    public:
        bool Invoke(const char* a_methodName, GFxValue* a_result, const GFxValue* a_args, std::uint32_t a_numArgs);
        void CreateString(GFxValue* a_value, const char* a_string);
        void CreateArray(GFxValue* a_value);
        void CreateObject(GFxValue* a_value, const char* a_className = nullptr, const GFxValue* a_args = nullptr, std::uint32_t a_numArgs = 0);
        void CreateFunction(GFxValue* a_value, GFxFunctionHandler* a_function, void* a_userData = nullptr);
    };

    class GFxMovieView : public GFxMovie
    {
    public:
        enum class HEResult : std::uint32_t { kNotHandled, kHandled };
        HEResult HandleEvent(const GFxEvent& a_event);
    };

    class GFxFunctionHandler
    {
    public:
        struct Params
        {
            GFxValue*     retVal;
            GFxMovie*     movie;
            GFxValue*     thisPtr;
            GFxValue*     argsWithThisRef;
            GFxValue*     args;
            std::uint32_t argCount;
            void*         userData;
        };
        virtual ~GFxFunctionHandler() = default;
        virtual void Call(Params& a_params) = 0;
    };

    // ---------------------------------------------------------------- forms / menus
    class BSString
    {
    public:
        [[nodiscard]] const char* c_str() const;
    };

    class TESForm
    {
    public:
        [[nodiscard]] FormID GetFormID() const;
        static TESForm*      LookupByID(FormID a_formID);
        template <class T>
        static T* LookupByID(FormID a_formID);
    };

    class TESDescription
    {
    public:
        void GetDescription(BSString& a_out, TESForm* a_parent, std::uint32_t a_fieldType = 'CSED');
    };

    class TESObjectBOOK : public TESForm, public TESDescription
    {
    public:
        [[nodiscard]] const char* GetName() const;
    };

    enum class UI_MESSAGE_TYPE : std::uint32_t
    {
        kUpdate,
        kShow,
        kReshow,
        kHide,
        kForceHide,
        kInventoryUpdate,
        kScaleformEvent,
        kUserEvent
    };

    enum class UI_MESSAGE_RESULTS : std::uint32_t
    {
        kHandled,
        kIgnore,
        kPassOn
    };

    template <class E>
    struct EnumSet
    {
        E operator*() const;
    };

    class IUIMessageData
    {
    public:
        virtual ~IUIMessageData() = default;
    };

    class BSUIMessageData : public IUIMessageData
    {
    public:
        BSFixedString fixedStr;
        static void   SendUIStringMessage(const BSFixedString& a_menuName, UI_MESSAGE_TYPE a_type, const BSFixedString& a_strData);
    };

    class UIMessage
    {
    public:
        BSFixedString            menu;
        EnumSet<UI_MESSAGE_TYPE> type;
        IUIMessageData*          data;
    };

    class BookMenu
    {
    public:
        static constexpr std::string_view MENU_NAME = "Book Menu";
        struct RUNTIME_DATA
        {
            GPtr<GFxMovieView> book;
        };
        RUNTIME_DATA&         GetRuntimeData();
        static TESObjectBOOK* GetTargetForm();
    };
    inline constexpr std::array<REL::VariantID, 1> VTABLE_BookMenu{ REL::VariantID(0, 0, 0) };

    class Console
    {
    public:
        static constexpr std::string_view MENU_NAME = "Console";
    };

    class UI
    {
    public:
        static UI* GetSingleton();
        template <class T>
        GPtr<T> GetMenu();
        bool    IsMenuOpen(std::string_view a_menuName) const;
    };

    class ControlMap
    {
    public:
        static ControlMap* GetSingleton();
        void               AllowTextInput(bool a_allow);
    };

    class UserEvents
    {
    public:
        static UserEvents* GetSingleton();
        BSFixedString      accept;
        BSFixedString      cancel;
        BSFixedString      prevPage;
        BSFixedString      nextPage;
    };

    // ---------------------------------------------------------------- input
    enum class INPUT_DEVICE : std::uint32_t
    {
        kKeyboard,
        kMouse,
        kGamepad
    };

    class CharEvent;
    class ButtonEvent;

    class InputEvent
    {
    public:
        [[nodiscard]] INPUT_DEVICE GetDevice() const;
        CharEvent*                 AsCharEvent();
        const CharEvent*           AsCharEvent() const;
        ButtonEvent*               AsButtonEvent();
        const ButtonEvent*         AsButtonEvent() const;
        InputEvent*                next;
    };

    class CharEvent : public InputEvent
    {
    public:
        std::uint32_t keyCode;
    };

    class ButtonEvent : public InputEvent
    {
    public:
        [[nodiscard]] std::uint32_t GetIDCode() const;
        [[nodiscard]] bool          IsDown() const;
        [[nodiscard]] bool          IsHeld() const;
        [[nodiscard]] bool          IsUp() const;
        [[nodiscard]] float         HeldDuration() const;
    };

    enum class BSEventNotifyControl : std::uint32_t
    {
        kContinue,
        kStop
    };

    template <class T>
    class BSTEventSource
    {
    public:
        void SendEvent(const T* a_event);
    };

    template <class T>
    class BSTEventSink
    {
    public:
        virtual ~BSTEventSink() = default;
        virtual BSEventNotifyControl ProcessEvent(const T* a_event, BSTEventSource<T>* a_source) = 0;
    };

    class BSWin32KeyboardDevice
    {
    public:
        [[nodiscard]] bool IsPressed(std::uint32_t a_keyCode) const;
    };

    class BSInputDeviceManager
    {
    public:
        static BSInputDeviceManager* GetSingleton();
        BSWin32KeyboardDevice*       GetKeyboard();
        template <class T>
        void AddEventSink(BSTEventSink<T>* a_sink);
    };
}
