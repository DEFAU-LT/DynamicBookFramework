// Built without the precompiled header (see CMakeLists.txt): only <Windows.h>, no game headers.
#include "engine/Clipboard.h"

#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include <Windows.h>

#include <cstring>

namespace engine::Clipboard
{
    std::optional<std::u16string> GetText()
    {
        if (!::IsClipboardFormatAvailable(CF_UNICODETEXT) || !::OpenClipboard(nullptr)) {
            return std::nullopt;
        }
        std::optional<std::u16string> text;
        if (HANDLE handle = ::GetClipboardData(CF_UNICODETEXT)) {
            if (const auto* data = static_cast<const wchar_t*>(::GlobalLock(handle))) {
                static_assert(sizeof(wchar_t) == sizeof(char16_t));
                text = std::u16string(reinterpret_cast<const char16_t*>(data));
                ::GlobalUnlock(handle);
            }
        }
        ::CloseClipboard();
        return text;
    }

    bool SetText(std::u16string_view a_text)
    {
        if (!::OpenClipboard(nullptr)) {
            return false;
        }
        ::EmptyClipboard();
        const std::size_t bytes = (a_text.size() + 1) * sizeof(char16_t);
        HGLOBAL           memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
        bool              ok = false;
        if (memory) {
            if (auto* data = static_cast<char16_t*>(::GlobalLock(memory))) {
                std::memcpy(data, a_text.data(), a_text.size() * sizeof(char16_t));
                data[a_text.size()] = 0;
                ::GlobalUnlock(memory);
                ok = ::SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
            }
            if (!ok) {
                ::GlobalFree(memory);
            }
        }
        ::CloseClipboard();
        return ok;
    }
}
