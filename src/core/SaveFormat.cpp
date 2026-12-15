#include "core/SaveFormat.h"

#include "core/Utf.h"

#include <algorithm>
#include <utility>

namespace core
{
    namespace
    {
        class Writer
        {
        public:
            void U8(std::uint8_t v) { _out.push_back(v); }
            void U16(std::uint16_t v)
            {
                U8(static_cast<std::uint8_t>(v));
                U8(static_cast<std::uint8_t>(v >> 8));
            }
            void U32(std::uint32_t v)
            {
                U16(static_cast<std::uint16_t>(v));
                U16(static_cast<std::uint16_t>(v >> 16));
            }
            void Str(std::u16string_view v)
            {
                const std::string utf8 = ToUtf8(v);
                U32(static_cast<std::uint32_t>(utf8.size()));
                _out.insert(_out.end(), utf8.begin(), utf8.end());
            }
            std::vector<std::uint8_t> Take() { return std::move(_out); }

        private:
            std::vector<std::uint8_t> _out;
        };

        class Reader
        {
        public:
            explicit Reader(std::span<const std::uint8_t> a_bytes) :
                _bytes(a_bytes) {}

            bool U8(std::uint8_t& v)
            {
                if (_pos >= _bytes.size()) return false;
                v = _bytes[_pos++];
                return true;
            }
            bool U16(std::uint16_t& v)
            {
                std::uint8_t a = 0, b = 0;
                if (!U8(a) || !U8(b)) return false;
                v = static_cast<std::uint16_t>(a | (b << 8));
                return true;
            }
            bool U32(std::uint32_t& v)
            {
                std::uint16_t a = 0, b = 0;
                if (!U16(a) || !U16(b)) return false;
                v = a | (static_cast<std::uint32_t>(b) << 16);
                return true;
            }
            bool Str(std::u16string& v)
            {
                std::uint32_t len = 0;
                if (!U32(len) || _bytes.size() - _pos < len) return false;
                v = ToUtf16(std::string_view(reinterpret_cast<const char*>(_bytes.data() + _pos), len));
                _pos += len;
                return true;
            }
            // A count of items that each take at least a_minBytes: rejects absurd counts early.
            bool Count(std::uint32_t& v, std::size_t a_minBytes)
            {
                return U32(v) && v <= (_bytes.size() - _pos) / a_minBytes;
            }
            [[nodiscard]] bool AtEnd() const { return _pos == _bytes.size(); }

        private:
            std::span<const std::uint8_t> _bytes;
            std::size_t                   _pos{ 0 };
        };

        void WriteDoc(Writer& w, const RichText& a_doc)
        {
            RichText doc = a_doc;
            doc.Compact();
            w.U32(static_cast<std::uint32_t>(doc.styles.size()));
            for (const auto& s : doc.styles) {
                w.Str(s.face);
                w.U16(s.size);
                w.U32(s.color);
                w.U8(static_cast<std::uint8_t>((s.bold ? 1 : 0) | (s.italic ? 2 : 0) | (s.underline ? 4 : 0) |
                                               (s.ink == InkMark::kCrossed ? 8 : 0) | (s.ink == InkMark::kBlacked ? 16 : 0)));
                w.Str(s.extra);
            }
            w.U32(static_cast<std::uint32_t>(doc.images.size()));
            for (const auto& img : doc.images) {
                w.Str(img.src);
                w.U16(img.width);
                w.U16(img.height);
            }
            w.U8(static_cast<std::uint8_t>(doc.tailAlign));
            w.Str(doc.text);

            std::vector<std::pair<std::uint32_t, std::uint32_t>> runs;
            for (const auto a : doc.attrs) {
                if (!runs.empty() && runs.back().second == a) {
                    ++runs.back().first;
                } else {
                    runs.emplace_back(1, a);
                }
            }
            w.U32(static_cast<std::uint32_t>(runs.size()));
            for (const auto& [len, attr] : runs) {
                w.U32(len);
                w.U32(attr);
            }
        }

        bool ReadDoc(Reader& r, RichText& a_doc)
        {
            RichText      doc;
            std::uint32_t count = 0;
            if (!r.Count(count, 15)) return false;
            doc.styles.clear();
            for (std::uint32_t i = 0; i < count; ++i) {
                CharStyle    s;
                std::uint8_t flags = 0;
                if (!r.Str(s.face) || !r.U16(s.size) || !r.U32(s.color) || !r.U8(flags) || !r.Str(s.extra)) return false;
                s.bold = flags & 1;
                s.italic = flags & 2;
                s.underline = flags & 4;
                s.ink = (flags & 16) ? InkMark::kBlacked : (flags & 8) ? InkMark::kCrossed : InkMark::kNone;
                doc.styles.push_back(std::move(s));
            }
            if (doc.styles.empty()) doc.styles.emplace_back();

            if (!r.Count(count, 8)) return false;
            for (std::uint32_t i = 0; i < count; ++i) {
                Image img;
                if (!r.Str(img.src) || !r.U16(img.width) || !r.U16(img.height)) return false;
                doc.images.push_back(std::move(img));
            }
            std::uint8_t align = 0;
            if (!r.U8(align) || align > static_cast<std::uint8_t>(Align::kJustify)) return false;
            doc.tailAlign = static_cast<Align>(align);
            if (!r.Str(doc.text)) return false;

            if (!r.Count(count, 8)) return false;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint32_t len = 0, attr = 0;
                if (!r.U32(len) || !r.U32(attr) || len > doc.text.size() - doc.attrs.size()) return false;
                doc.attrs.insert(doc.attrs.end(), len, attr);
            }
            if (doc.attrs.size() != doc.text.size()) return false;

            // every attribute must point into its table
            for (std::size_t i = 0; i < doc.text.size(); ++i) {
                const char16_t c = doc.text[i];
                const auto     a = doc.attrs[i];
                const bool     valid = IsTerminator(c) ? a <= static_cast<std::uint32_t>(Align::kJustify) :
                                       c == kImage     ? a < doc.images.size() :
                                                         a < doc.styles.size();
                if (!valid) return false;
            }
            a_doc = std::move(doc);
            return true;
        }
    }

    std::vector<std::uint8_t> EncodeBooks(std::span<const StoredBook> a_books)
    {
        Writer w;
        w.U32(static_cast<std::uint32_t>(a_books.size()));
        for (const auto& book : a_books) {
            w.U32(book.formID);
            WriteDoc(w, book.doc);
        }
        return w.Take();
    }

    std::optional<std::vector<StoredBook>> DecodeBooks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version)
    {
        if (a_version != 1 && a_version != 2) {
            return std::nullopt;
        }
        Reader                  r(a_bytes);
        std::uint32_t           count = 0;
        std::vector<StoredBook> books;
        if (!r.Count(count, 8)) {
            return std::nullopt;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            StoredBook book;
            if (!r.U32(book.formID)) {
                return std::nullopt;
            }
            if (a_version == 1) {
                std::u16string text;
                if (!r.Str(text)) return std::nullopt;
                book.doc = RichText::Plain(text);
            } else if (!ReadDoc(r, book.doc)) {
                return std::nullopt;
            }
            books.push_back(std::move(book));
        }
        if (!r.AtEnd()) {
            return std::nullopt;  // trailing garbage: treat as corrupt
        }
        return books;
    }

    std::vector<std::uint8_t> EncodeBookmarks(std::span<const StoredBookmarks> a_books)
    {
        Writer w;
        w.U32(static_cast<std::uint32_t>(a_books.size()));
        for (const auto& book : a_books) {
            w.U32(book.formID);
            w.U32(static_cast<std::uint32_t>(book.marks.size()));
            for (const auto& mark : book.marks) {
                w.U32(static_cast<std::uint32_t>(mark.position));
                w.U32(mark.color);
                w.Str(mark.label);
            }
        }
        return w.Take();
    }

    std::optional<std::vector<StoredBookmarks>> DecodeBookmarks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version)
    {
        if (a_version != kBookmarksVersion) {
            return std::nullopt;
        }
        Reader                       r(a_bytes);
        std::uint32_t                count = 0;
        std::vector<StoredBookmarks> books;
        if (!r.Count(count, 8)) {
            return std::nullopt;
        }
        books.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            StoredBookmarks book;
            std::uint32_t   marks = 0;
            if (!r.U32(book.formID) || !r.Count(marks, 12)) {
                return std::nullopt;
            }
            for (std::uint32_t m = 0; m < marks; ++m) {
                Bookmark      mark;
                std::uint32_t position = 0;
                if (!r.U32(position) || !r.U32(mark.color) || !r.Str(mark.label)) {
                    return std::nullopt;
                }
                mark.position = position;
                book.marks.push_back(std::move(mark));
            }
            books.push_back(std::move(book));
        }
        if (!r.AtEnd()) {
            return std::nullopt;
        }
        return books;
    }

    std::vector<std::uint8_t> EncodeCreatedBooks(std::span<const CreatedBook> a_books)
    {
        Writer w;
        w.U32(static_cast<std::uint32_t>(a_books.size()));
        for (const auto& book : a_books) {
            w.U32(book.formID);
            w.U32(book.templateID);
            w.Str(book.title);
        }
        return w.Take();
    }

    std::optional<std::vector<CreatedBook>> DecodeCreatedBooks(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version)
    {
        if (a_version != kCreatedBooksVersion) {
            return std::nullopt;
        }
        Reader                   r(a_bytes);
        std::uint32_t            count = 0;
        std::vector<CreatedBook> books;
        if (!r.Count(count, 12)) {
            return std::nullopt;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            CreatedBook book;
            if (!r.U32(book.formID) || !r.U32(book.templateID) || !r.Str(book.title)) {
                return std::nullopt;
            }
            books.push_back(std::move(book));
        }
        if (!r.AtEnd()) {
            return std::nullopt;
        }
        return books;
    }
}
