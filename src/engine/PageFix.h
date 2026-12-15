#pragma once

// The black page fix (docs/Design.md 10l). The book's pages are drawn into page images one after the
// other; each starts with the paper texture copied in (an ImageSpaceManager effect). The first copy
// always lands whole. A later one follows Scaleform's drawing of the previous page, which can leave
// the vertices' shape (primitive topology) as lines: the paper's quad then came out as a few lines,
// a black page with a diagonal paper line. The copy call is hooked; each later copy gets the first
// one's topology back. SE and AE (the call is found by its bytes); not VR.
namespace engine::PageFix
{
    void Install();  // at plugin load
}
