#pragma once

// Native functions for book.swf, published by SKSE as _global.skse.plugins.NewMod.*
//
//   OnBookOpen(html:String, isNote:Boolean) : Void     book text arrived (vanilla SetBookText)
//   GetSlotText(slot:Number)                : String   text for render-target slot 0..3
//   TurnPage(delta:Number)                  : Boolean  vanilla TurnPage rule, state in C++
//   PrepForClose()                          : Void
//   Log(msg:String)                         : Void     -> NewMod.log
//
// Natives only read or change C++ state; they never Invoke AS (see BookSession).

namespace game::ScaleformApi
{
    bool Register();
}
