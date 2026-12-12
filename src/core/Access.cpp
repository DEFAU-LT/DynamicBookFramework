#include "core/Access.h"

namespace core
{
    const char* ToString(Access a_access)
    {
        switch (a_access) {
        case Access::kFull: return "editable";
        case Access::kAppend: return "add only (original text locked)";
        case Access::kReadOnly: return "read-only";
        default: return "default";
        }
    }

    bool HasWriting(const RichText& a_doc)
    {
        for (const char16_t c : a_doc.text) {
            const bool blank = c == u' ' || c == u'\t' || c == u' ' || c == u'\r' || IsTerminator(c);
            if (!blank) {
                return true;  // includes kImage
            }
        }
        return false;
    }

    std::size_t LockedLength(const RichText& a_original, const RichText& a_current)
    {
        // trailing blank paragraphs of the original are not "text": writing may continue there
        std::size_t end = a_original.text.size();
        while (end > 0) {
            const char16_t c = a_original.text[end - 1];
            if (c != u' ' && c != u'\t' && c != u' ' && c != u'\r' && !IsTerminator(c)) {
                break;
            }
            --end;
        }
        const std::size_t limit = std::min(end, a_current.text.size());
        std::size_t       same = 0;
        while (same < limit && a_original.text[same] == a_current.text[same]) {
            ++same;
        }
        return same;
    }
}
