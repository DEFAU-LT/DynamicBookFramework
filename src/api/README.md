# api/

Public API for other mods. Header for other plugins: `include/DynamicBookFrameworkAPI.h`
(copy it; no other dependency). Design and function list: docs/Design.md section 3b.
Rules: depends on `engine/` only; additions only within a major version.
Papyrus functions come later (they need the Creation Kit compiler) and call the same engine functions.
