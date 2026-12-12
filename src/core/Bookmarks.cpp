#include "core/Bookmarks.h"

#include <algorithm>

namespace core
{
    std::size_t Insert(Bookmarks& a_marks, Bookmark a_mark)
    {
        const auto it = std::ranges::upper_bound(a_marks, a_mark.position, {}, &Bookmark::position);
        const auto index = static_cast<std::size_t>(it - a_marks.begin());
        a_marks.insert(it, std::move(a_mark));
        return index;
    }

    void FollowEdit(Bookmarks& a_marks, std::u16string_view a_before, std::u16string_view a_after)
    {
        if (a_marks.empty() || a_before == a_after) {
            return;
        }
        // A bookmark sticks to the text right after it: anything inserted in front of it, also exactly
        // at its spot (Enter, typing), pushes it along with that text. A bookmark at the very end of the
        // book has no text after it: writing there keeps it at the start of the new writing.
        const std::size_t n = a_before.size(), m = a_after.size(), shortest = std::min(n, m);
        std::size_t       prefix = 0, suffix = 0;
        while (prefix < shortest && a_before[prefix] == a_after[prefix]) {
            ++prefix;
        }
        while (suffix < shortest && a_before[n - 1 - suffix] == a_after[m - 1 - suffix]) {
            ++suffix;
        }

        for (auto& mark : a_marks) {
            std::size_t& x = mark.position;
            if (prefix + suffix >= shortest) {
                // only an insertion or only a deletion; where exactly can be ambiguous when letters
                // repeat ("tw|o" / "th|ree"): take the place that keeps the bookmark with its text
                if (m > n) {
                    const std::size_t at = n - suffix;  // the insertion as far left as possible
                    const bool        appended = prefix == n;
                    if (x >= at && !(appended && x == n)) {
                        x += m - n;
                    }
                } else {
                    const std::size_t removed = n - m;
                    const std::size_t from = m - suffix;  // the deletion as far left as possible
                    if (x >= from + removed) {
                        x -= removed;  // its text survived: move with it
                    } else if (x > from) {
                        x = from;  // its text was deleted: where it was
                    }
                }
            } else {
                // one replaced range [prefix, n - suffix) -> [prefix, m - suffix)
                if (x >= n - suffix) {
                    x = x - (n - suffix) + (m - suffix);
                } else if (x > prefix) {
                    x = prefix;
                }
            }
            x = std::min(x, m);
        }
        std::ranges::stable_sort(a_marks, {}, &Bookmark::position);
    }
}
