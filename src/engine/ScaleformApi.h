#pragma once

// Native functions for book.swf, published by SKSE as _global.skse.plugins.DynamicBookFramework.*
//
//   OnBookOpen(html, isNote, booksVanilla, handwrittenVanilla) : Number
//                                           book text arrived (vanilla SetBookText); returns which
//                                           bold/italic font copies to use (1 books, 2 handwriting)
//   GetSlotText(slot:Number)                : String   text for render-target slot 0..3
//   TurnPage(delta:Number)                  : Boolean  vanilla TurnPage rule, state in C++
//   PrepForClose()                          : Void
//   OnPageOverflow()                        : Void     edit field holds more than a page
//   OnEditBoundary(direction:Number)        : Void     +-1 caret left the page, +-2 delete across the edge
//   Log(msg:String)                         : Void     -> DynamicBookFramework.log
//
// Natives only read or change C++ state; they never Invoke AS (see BookSession).

namespace engine::ScaleformApi
{
    bool Register();
}
