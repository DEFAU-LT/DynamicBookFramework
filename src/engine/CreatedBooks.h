#pragma once

// Books created in game (docs/Design.md 10f). The engine makes the form and keeps it in the save
// (a runtime 0xFF FormID with a change record); the save keeps only the form's flags, so the
// framework stores what each book is (title, the book it looks like) in the cosave and fills the
// form in on every load. No other mod is needed (DPF / DFG are not used: their slots are global,
// not per save).
//
// A created book is never removed from the save once made: the engine would reuse its FormID at
// once, and a copy lying in the world would load with an unrelated base form.

#include "core/SaveFormat.h"

namespace engine::CreatedBooks
{
    // Main thread. A new book that looks like a_template (model, weight, value, sounds, keywords,
    // tome or note), titled a_title, with an empty text. nullptr if the game could not make the form.
    RE::TESObjectBOOK* Create(const RE::TESObjectBOOK* a_template, std::string_view a_title);

    [[nodiscard]] bool IsCreated(RE::FormID a_book);
    [[nodiscard]] RE::FormID TemplateOf(RE::FormID a_book);  // the book it looks like; 0: none, or not a created book
    bool               SetTitle(RE::FormID a_book, std::string_view a_title);  // main thread
    [[nodiscard]] std::size_t Count();

    // Storage's cosave callbacks.
    void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void Revert();

    // kPostLoadGame: copies lying in loaded cells got their 3D while the form was still empty.
    void RebuildWorldCopies();
}
