import gfx.io.GameDelegate;

/*
 * DynamicBookFramework book.swf - replaces __Packages.BookMenu in the vanilla book.swf (see swf/build-swf.ps1).
 *
 * The engine contract is unchanged (docs/BookSystem.md):
 *   GameDelegate callbacks  SetBookText(text, isNote), TurnPage(delta) -> Boolean, PrepForClose()
 *   called every frame      BookMenu.BookMenuInstance.ShowPageAtOffset(i)  for render target i = 0..3
 *
 * What changed: this movie no longer owns pages. C++ (the DynamicBookFramework plugin) owns the text, the
 * pagination and the page window; this movie only
 *   - measures how much text fits on a page (MeasurePage, uses the hidden reference field)
 *   - shows the 4 slots C++ hands out (RefreshSlots pulls GetSlotText)
 *   - turns one slot into an input field while the player types (BeginEdit / EndEdit)
 * Natives: _global.skse.plugins.DynamicBookFramework.{OnBookOpen, GetSlotText, TurnPage, PrepForClose, Log}
 */
class BookMenu extends MovieClip
{
	static var NOTE_WIDTH: Number = 400;
	static var NOTE_X_OFFSET: Number = 20;
	static var NOTE_Y_OFFSET: Number = 10;
	static var SLOT_COUNT: Number = 4;
	static var INK_CROSS: String = "dbf:cross";  // crossed out (rough lines)
	static var INK_BLACK: String = "dbf:black";  // blacked out (ink bars)
	static var INK_COLOR: Number = 0x1E1712;

	static var BookMenuInstance: Object;

	/* Stage elements */
	var ReferenceTextInstance: MovieClip;

	var ReferenceText_mc: MovieClip;
	var ReferenceTextField: TextField;
	var RefTextFieldTextFormat: TextFormat;
	var BodyTextFormat: TextFormat;

	var Slots: Array;
	var bNote: Boolean;
	var iMaxPageHeight: Number;
	var iEditSlot: Number;
	var iEditExtra: Number;  // characters Flash adds after the page text (the paragraph it closes)
	var iAnchor: Number;     // fixed end of a Shift selection, -1 = none
	var bEditInk: Boolean;   // the page being edited has crossed / blacked out text
	var bBooksCopies: Boolean;        // bold/italic use DBF_Books (vanilla book font active)
	var bHandwrittenCopies: Boolean;  // bold/italic use DBF_Handwritten

	function BookMenu()
	{
		super();
		BookMenu.BookMenuInstance = this;
		Slots = new Array();
		bNote = false;
		iEditSlot = -1;
		iEditExtra = 0;
		iAnchor = -1;
		bEditInk = false;
		bBooksCopies = true;
		bHandwrittenCopies = true;
		ReferenceText_mc = ReferenceTextInstance;
		RefTextFieldTextFormat = ReferenceText_mc.PageTextField.getTextFormat();
		// Style of a new paragraph started with Enter: the page's normal text, left aligned.
		BodyTextFormat = ReferenceText_mc.PageTextField.getTextFormat();
		BodyTextFormat.bold = false;
		BodyTextFormat.italic = false;
		BodyTextFormat.underline = false;
		BodyTextFormat.align = "left";
	}

	function onLoad(): Void
	{
		ReferenceText_mc._visible = false;
		ReferenceTextField = ReferenceText_mc.PageTextField;
		ReferenceTextField.noTranslate = true;
		ReferenceTextField.setTextFormat(RefTextFieldTextFormat);
		ReferenceTextField.setNewTextFormat(RefTextFieldTextFormat);
		iMaxPageHeight = ReferenceTextField._height;
		GameDelegate.addCallBack("SetBookText", this, "SetBookText");
		GameDelegate.addCallBack("TurnPage", this, "TurnPage");
		GameDelegate.addCallBack("PrepForClose", this, "PrepForClose");
	}

	function Native(): Object
	{
		return _global.skse.plugins.DynamicBookFramework;
	}

	/* ---------------------------------------------------------------- engine callbacks */

	function SetBookText(astrText: String, abNote: Boolean): Void
	{
		bNote = abNote;
		ReferenceTextField.verticalAutoSize = "top";
		if (bNote)
			ReferenceTextField._width = BookMenu.NOTE_WIDTH;
		CreateSlots();

		var api: Object = Native();
		if (api == undefined) {
			// Plugin missing: show something instead of a blank book.
			Slots[0].PageTextField.htmlText = "DynamicBookFramework.dll is not loaded.<br><br>" + astrText;
			return;
		}
		// Our bold/italic copies match the vanilla fonts exactly; a different width means a font mod
		// replaced the vanilla font, and bold/italic must stay in the player's font.
		var bBooksVanilla: Boolean = SameWidth("$SkyrimBooks", "DBF_Books");
		var bHandwrittenVanilla: Boolean = SameWidth("$HandwrittenFont", "DBF_Handwritten");
		var iCopies: Number = api.OnBookOpen(astrText, abNote, bBooksVanilla, bHandwrittenVanilla);
		bBooksCopies = (iCopies & 1) != 0;
		bHandwrittenCopies = (iCopies & 2) != 0;
	}

	function TurnPage(aiDelta: Number): Boolean
	{
		var api: Object = Native();
		if (api == undefined)
			return false;
		var bValidTurn: Boolean = api.TurnPage(aiDelta);
		if (bValidTurn)
			RefreshSlots();
		return bValidTurn;
	}

	function PrepForClose(): Void
	{
		var api: Object = Native();
		if (api != undefined) {
			api.PrepForClose();
			RefreshSlots();
		}
	}

	function ShowPageAtOffset(aiPageOffset: Number): Void
	{
		for (var i: Number = 0; i < Slots.length; i++)
			Slots[i]._visible = (i == aiPageOffset);
	}

	/* ---------------------------------------------------------------- called from C++ */

	// Page HTML in, [characters that fit on one page (at least one line), characters Flash holds] out.
	function MeasurePage(astrHtml: String): Array
	{
		var tf: TextField = ReferenceTextField;
		tf.htmlText = astrHtml;
		var iLines: Number = tf.numLines;
		var iTop: Number = 0;
		for (var iLine: Number = 0; iLine < iLines; iLine++) {
			var iOffset: Number = tf.getLineOffset(iLine);
			var metrics: Object = tf.getLineMetrics(iLine);
			var iBottom: Number = iTop + metrics.ascent + metrics.descent + 2;
			var bounds: Object = tf.getCharBoundaries(iOffset);
			if (bounds != undefined && bounds.bottom != undefined)
				iBottom = Math.max(iBottom, bounds.bottom);
			if (iLine > 0 && iBottom > iMaxPageHeight)
				return [iOffset, tf.length];
			iTop += metrics.ascent + metrics.descent + metrics.leading;
		}
		return [tf.length, tf.length];
	}

	// Pulls the text of every slot from C++ (the slot being edited keeps its live text).
	function RefreshSlots(): Void
	{
		var api: Object = Native();
		if (api == undefined)
			return;
		for (var i: Number = 0; i < Slots.length; i++) {
			if (i == iEditSlot)
				continue;
			var strHtml: String = api.GetSlotText(i);
			Slots[i].PageTextField.htmlText = strHtml == undefined ? "" : strHtml;
			DrawInk(i);
		}
	}

	// Makes slot aiSlot the input field. aiLength = characters of the page; Flash may hold one more
	// (it closes the last paragraph), which is never part of the page.
	function BeginEdit(aiSlot: Number, aiCaret: Number, aiLength: Number): Boolean
	{
		var tf: TextField = Slots[aiSlot].PageTextField;
		if (tf == undefined)
			return false;
		iEditSlot = aiSlot;
		iAnchor = -1;
		bEditInk = tf.htmlText.indexOf("dbf:") >= 0;
		iEditExtra = aiLength == undefined ? 0 : Math.max(0, tf.length - aiLength);
		tf.type = "input";
		tf.selectable = true;
		tf.multiline = true;
		tf.wordWrap = true;
		tf.mouseWheelEnabled = false;
		var menu: BookMenu = this;
		tf.onChanged = function(changedField: TextField): Void { menu.OnFieldChanged(changedField); };
		tf.onScroller = function(changedField: TextField): Void { if (changedField.scroll != 1) changedField.scroll = 1; };
		Selection.setFocus(tf);
		Selection.setSelection(Math.min(aiCaret, RealLength(tf)), Math.min(aiCaret, RealLength(tf)));
		return true;
	}

	// [htmlText, text, caret, extra, selectionBegin, selectionEnd] of the edited page
	// (text is authoritative, extra = trailing characters that are not part of the page).
	function PageState(tf: TextField): Array
	{
		var iReal: Number = RealLength(tf);
		var iBegin: Number = Selection.getBeginIndex();
		var iEnd: Number = Selection.getEndIndex();
		if (iBegin < 0 || iEnd < 0) {
			iBegin = iReal;
			iEnd = iReal;
		}
		var iCaret: Number = Selection.getCaretIndex();
		if (iCaret < 0)
			iCaret = iEnd;
		return [tf.htmlText, tf.text, Math.min(iCaret, iReal), iEditExtra, Math.min(iBegin, iReal), Math.min(iEnd, iReal)];
	}

	// The edited page as it is now, without ending the edit (undo checkpoints, copy).
	function PeekEdit(): Array
	{
		if (iEditSlot < 0)
			return undefined;
		return PageState(Slots[iEditSlot].PageTextField);
	}

	function SelectAll(): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		iAnchor = 0;
		Selection.setSelection(0, RealLength(tf));
	}

	function EndEdit(): Array
	{
		if (iEditSlot < 0)
			return undefined;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		var aResult: Array = PageState(tf);
		tf.onChanged = undefined;
		tf.onScroller = undefined;
		tf.type = "dynamic";
		tf.selectable = false;
		tf.scroll = 1;
		Selection.setFocus(null);
		iEditSlot = -1;
		return aResult;
	}

	function RealLength(tf: TextField): Number
	{
		return Math.max(0, tf.length - iEditExtra);
	}

	// No scrolling inside a page: when the text no longer fits, C++ moves the overflow onwards.
	function OnFieldChanged(tf: TextField): Void
	{
		tf.scroll = 1;
		if (bEditInk)
			DrawInk(iEditSlot);
		if (PageOverflows(tf)) {
			var api: Object = Native();
			if (api != undefined)
				api.OnPageOverflow();
		}
	}

	// Same rule as MeasurePage, on the live field (lines after the page text are ignored).
	function PageOverflows(tf: TextField): Boolean
	{
		var iReal: Number = RealLength(tf);
		var iTop: Number = 0;
		for (var iLine: Number = 0; iLine < tf.numLines; iLine++) {
			var iOffset: Number = tf.getLineOffset(iLine);
			if (iLine > 0 && iOffset >= iReal)
				return false;
			var metrics: Object = tf.getLineMetrics(iLine);
			var iBottom: Number = iTop + metrics.ascent + metrics.descent + 2;
			var bounds: Object = tf.getCharBoundaries(iOffset);
			if (bounds != undefined && bounds.bottom != undefined)
				iBottom = Math.max(iBottom, bounds.bottom);
			if (iLine > 0 && iBottom > iMaxPageHeight)
				return true;
			iTop += metrics.ascent + metrics.descent + metrics.leading;
		}
		return false;
	}

	function Boundary(aiDirection: Number): Void
	{
		var api: Object = Native();
		if (api != undefined)
			api.OnEditBoundary(aiDirection);
	}

	// Caret movement, selection and deletion, done here instead of by GFx (raw GFx key events are
	// not processed for this offscreen movie). aiKey uses GFx/VK codes. abShift extends the selection
	// (within the page).
	function EditKey(aiKey: Number, abShift: Boolean): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		var iLen: Number = RealLength(tf);
		var iBegin: Number = Selection.getBeginIndex();
		var iEnd: Number = Selection.getEndIndex();
		if (iBegin < 0 || iEnd < 0) {
			iBegin = iLen;
			iEnd = iLen;
		}
		var bSelection: Boolean = iBegin != iEnd;
		// the moving end of the selection
		var iActive: Number = iEnd;
		if (bSelection && iAnchor == iEnd)
			iActive = iBegin;
		var iCaret: Number = iActive;
		var iLine: Number;
		var iTarget: Number;
		var bMove: Boolean = true;

		switch (aiKey) {
			case 8: // Backspace
				bMove = false;
				if (bSelection) {
					tf.replaceText(iBegin, iEnd, "");
					iCaret = iBegin;
				} else if (iBegin > 0) {
					tf.replaceText(iBegin - 1, iBegin, "");
					iCaret = iBegin - 1;
				} else {
					Boundary(-2);  // join with the previous page
					return;
				}
				break;
			case 46: // Delete
				bMove = false;
				if (bSelection) {
					tf.replaceText(iBegin, iEnd, "");
				} else if (iBegin < iLen) {
					tf.replaceText(iBegin, iBegin + 1, "");
				} else {
					Boundary(2);  // pull in the next page
					return;
				}
				iCaret = iBegin;
				break;
			case 37: // Left
				if (bSelection && !abShift) {
					iCaret = iBegin;
				} else if (iActive == 0) {
					if (!abShift)
						Boundary(-1);
					return;
				} else {
					iCaret = iActive - 1;
				}
				break;
			case 39: // Right
				if (bSelection && !abShift) {
					iCaret = iEnd;
				} else if (iActive >= iLen) {
					if (!abShift)
						Boundary(1);
					return;
				} else {
					iCaret = iActive + 1;
				}
				break;
			case 36: // Home
				iCaret = tf.getLineOffset(LineOfChar(tf, iActive));
				break;
			case 35: // End
				iCaret = Math.min(iLen, LineEnd(tf, LineOfChar(tf, iActive)));
				break;
			case 38: // Up
			case 40: // Down
				iLine = LineOfChar(tf, iActive);
				iTarget = iLine + (aiKey == 38 ? -1 : 1);
				if (iTarget < 0) {
					if (abShift)
						iCaret = 0;
					else {
						Boundary(-1);
						return;
					}
				} else if (iTarget >= tf.numLines || tf.getLineOffset(iTarget) >= iLen) {
					if (abShift)
						iCaret = iLen;
					else {
						Boundary(1);
						return;
					}
				} else {
					var iColumn: Number = iActive - tf.getLineOffset(iLine);
					iCaret = Math.min(Math.min(tf.getLineOffset(iTarget) + iColumn, LineEnd(tf, iTarget)), iLen);
				}
				break;
			default:
				return;
		}

		if (bMove && abShift) {
			if (iAnchor < 0 || !bSelection)
				iAnchor = bSelection ? (iActive == iEnd ? iBegin : iEnd) : iActive;
			Selection.setSelection(Math.min(iAnchor, iCaret), Math.max(iAnchor, iCaret));
		} else {
			iAnchor = -1;
			Selection.setSelection(iCaret, iCaret);
		}
		if (!bMove)
			OnFieldChanged(tf);  // programmatic edits do not fire onChanged
	}

	function LineOfChar(tf: TextField, aiChar: Number): Number
	{
		for (var iLine: Number = tf.numLines - 1; iLine > 0; iLine--)
			if (tf.getLineOffset(iLine) <= aiChar)
				return iLine;
		return 0;
	}

	// Last caret position on a line (before its newline / before the next line's first char).
	function LineEnd(tf: TextField, aiLine: Number): Number
	{
		if (aiLine + 1 >= tf.numLines)
			return tf.length;
		return Math.max(tf.getLineOffset(aiLine), tf.getLineOffset(aiLine + 1) - 1);
	}

	function InsertText(astrText: String): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		tf.replaceSel(astrText);
		OnFieldChanged(tf);
	}

	// Bold / italic / underline / cross out / black out: on the selection, or for the text typed next.
	// A property already on the whole selection is switched off, otherwise on.
	// Vanilla book fonts have no bold or italic copies, so bold / italic text switches to ours
	// (DBF_Books / DBF_Handwritten, added to this movie by the build).
	function ToggleFormat(astrKind: String): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		var iBegin: Number = Selection.getBeginIndex();
		var iEnd: Number = Selection.getEndIndex();
		var bSelection: Boolean = iBegin >= 0 && iEnd > iBegin;
		var current: TextFormat = bSelection ? tf.getTextFormat(iBegin, iEnd) : tf.getNewTextFormat();
		var change: TextFormat = new TextFormat();
		if (astrKind == "bold")
			change.bold = current.bold != true;
		else if (astrKind == "italic")
			change.italic = current.italic != true;
		else if (astrKind == "underline")
			change.underline = current.underline != true;
		else if (astrKind == "cross" || astrKind == "black") {
			var strUrl: String = "dbf:" + astrKind;
			change.url = current.url == strUrl ? "" : strUrl;
			bEditInk = true;
		} else
			return;
		var bStyleOn: Boolean = change.bold == true || change.italic == true;

		if (bSelection) {
			// per run of one font, so each run gets its own styled copy
			var i: Number = iBegin;
			while (i < iEnd) {
				var strFont: String = tf.getTextFormat(i, i + 1).font;
				var j: Number = i + 1;
				while (j < iEnd && tf.getTextFormat(j, j + 1).font == strFont)
					j++;
				var runChange: TextFormat = new TextFormat();
				runChange.bold = change.bold;
				runChange.italic = change.italic;
				runChange.underline = change.underline;
				runChange.url = change.url;
				if (bStyleOn)
					runChange.font = StyledFont(strFont);
				tf.setTextFormat(i, j, runChange);
				i = j;
			}
			Selection.setSelection(iBegin, iEnd);
		} else {
			var typing: TextFormat = tf.getNewTextFormat();
			if (change.bold != undefined) typing.bold = change.bold;
			if (change.italic != undefined) typing.italic = change.italic;
			if (change.underline != undefined) typing.underline = change.underline;
			if (change.url != undefined) typing.url = change.url;
			if (bStyleOn)
				typing.font = StyledFont(typing.font);
			tf.setNewTextFormat(typing);
		}
		OnFieldChanged(tf);  // bold or another font can make the page overflow
	}

	// The font that has bold / italic copies for a vanilla book font (when they are in use).
	function StyledFont(astrFont: String): String
	{
		if (astrFont == "$HandwrittenFont" || astrFont == "$HandwrittenBold" || astrFont == "SkyrimBooks_Handwritten_Bold" || astrFont == "DBF_Handwritten")
			return bHandwrittenCopies ? "DBF_Handwritten" : astrFont;
		if (astrFont == undefined || astrFont == null || astrFont == "" || astrFont == "$SkyrimBooks" || astrFont == "SkyrimBooks_Gaelic" || astrFont == "DBF_Books")
			return bBooksCopies ? "DBF_Books" : astrFont;
		return astrFont;  // other fonts (Daedric, Dwemer...) have no copies: unchanged
	}

	function SameWidth(astrFace: String, astrCopy: String): Boolean
	{
		return Math.abs(TextWidth(astrFace) - TextWidth(astrCopy)) < 0.5;
	}

	function TextWidth(astrFace: String): Number
	{
		var tf: TextField = ReferenceTextField;
		tf.htmlText = "<FONT FACE=\"" + astrFace + "\" SIZE=\"40\">Hamburgefonstiv Wyrmquest 0123</FONT>";
		var iWidth: Number = tf.textWidth;
		tf.htmlText = "";
		return iWidth;
	}

	/* ---------------------------------------------------------------- ink (crossed / blacked out) */

	// Draws the ink of slot aiSlot over its text. Marks travel as links (<A HREF="dbf:cross">), so the
	// text itself is never changed. Jitter comes from the character position: redraws look identical.
	function DrawInk(aiSlot: Number): Void
	{
		var mc: MovieClip = Slots[aiSlot];
		if (mc == undefined)
			return;
		var ink: MovieClip = mc.Ink_mc;
		ink.clear();
		var tf: TextField = mc.PageTextField;
		if (aiSlot == iEditSlot ? !bEditInk : tf.htmlText.indexOf("dbf:") < 0)
			return;
		var iLen: Number = tf.length;
		var i: Number = 0;
		while (i < iLen) {
			var strKind: String = tf.getTextFormat(i, i + 1).url;
			if (strKind != BookMenu.INK_CROSS && strKind != BookMenu.INK_BLACK) {
				i++;
				continue;
			}
			var iLine: Number = LineOfChar(tf, i);
			var j: Number = i;
			while (j < iLen && tf.text.charCodeAt(j) != 13 && tf.getTextFormat(j, j + 1).url == strKind && LineOfChar(tf, j) == iLine)
				j++;
			if (j > i)
				DrawInkRun(ink, tf, i, j, strKind == BookMenu.INK_BLACK);
			i = Math.max(j, i + 1);
		}
	}

	function DrawInkRun(ink: MovieClip, tf: TextField, aiFrom: Number, aiTo: Number, abBlack: Boolean): Void
	{
		var first: Object = tf.getCharBoundaries(aiFrom);
		var last: Object = tf.getCharBoundaries(aiTo - 1);
		while (first == undefined && aiFrom < aiTo - 1)
			first = tf.getCharBoundaries(++aiFrom);
		while (last == undefined && aiTo - 1 > aiFrom)
			last = tf.getCharBoundaries(--aiTo - 1);
		if (first == undefined || last == undefined)
			return;
		var x0: Number = tf._x + first.x;
		var x1: Number = tf._x + last.x + last.width;
		var top: Number = tf._y + Math.min(first.y, last.y);
		var h: Number = Math.max(first.height, last.height);
		if (x1 <= x0 || h <= 0)
			return;
		var step: Number = 9;
		var x: Number;
		var n: Number = aiFrom * 7;
		if (abBlack) {
			// a solid, slightly uneven ink bar
			ink.lineStyle();
			ink.beginFill(BookMenu.INK_COLOR, 92);
			ink.moveTo(x0 - 1, top + h * 0.14 + Jitter(n) * h * 0.08);
			for (x = x0 + step; x < x1; x += step)
				ink.lineTo(x, top + h * 0.14 + Jitter(++n) * h * 0.1);
			ink.lineTo(x1 + 1, top + h * 0.14 + Jitter(++n) * h * 0.08);
			ink.lineTo(x1 + 1 + Jitter(++n) * 2, top + h * 0.9 + Jitter(++n) * h * 0.08);
			for (x = x1 - step; x > x0; x -= step)
				ink.lineTo(x, top + h * 0.9 + Jitter(++n) * h * 0.1);
			ink.lineTo(x0 - 1, top + h * 0.9 + Jitter(++n) * h * 0.08);
			ink.endFill();
		} else {
			// two rough strokes through the words
			var thickness: Number = Math.max(3, h * 0.14);
			for (var stroke: Number = 0; stroke < 2; stroke++) {
				var y: Number = top + h * (stroke == 0 ? 0.52 : 0.62);
				ink.lineStyle(stroke == 0 ? thickness : thickness * 0.75, BookMenu.INK_COLOR, stroke == 0 ? 90 : 70);
				ink.moveTo(x0 - 2, y + Jitter(++n) * h * 0.08);
				for (x = x0 + step; x < x1; x += step)
					ink.lineTo(x, y + Jitter(++n) * h * 0.08);
				ink.lineTo(x1 + 2, y + Jitter(++n) * h * 0.08);
			}
		}
	}

	// deterministic pseudo-random value in [-0.5, 0.5)
	function Jitter(aiSeed: Number): Number
	{
		var v: Number = Math.sin(aiSeed * 12.9898) * 43758.5453;
		return v - Math.floor(v) - 0.5;
	}

	// Enter: new paragraph. Typing on in the same paragraph keeps its style; a new empty paragraph
	// starts in the normal book style (so a line after a title is not title-sized).
	function InsertParagraph(): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		tf.replaceSel("\r");
		var iCaret: Number = Selection.getCaretIndex();
		OnFieldChanged(tf);
		var bEmptyParagraph: Boolean = iCaret >= tf.length || tf.text.charCodeAt(iCaret) == 13;
		if (bEmptyParagraph) {
			if (iCaret < tf.length)
				tf.setTextFormat(iCaret, iCaret + 1, BodyTextFormat);
			tf.setNewTextFormat(BodyTextFormat);
		}
	}

	/* ---------------------------------------------------------------- helpers */

	function CreateSlots(): Void
	{
		for (var j: Number = 0; j < Slots.length; j++)
			Slots[j].removeMovieClip();
		Slots = new Array();

		for (var i: Number = 0; i < BookMenu.SLOT_COUNT; i++) {
			var Slot_mc: MovieClip = ReferenceText_mc.duplicateMovieClip("Slot" + i, getNextHighestDepth());
			var tf: TextField = Slot_mc.PageTextField;
			tf.noTranslate = true;
			tf.setNewTextFormat(RefTextFieldTextFormat);
			tf.text = "";
			if (bNote) {
				tf._width = BookMenu.NOTE_WIDTH;
				Slot_mc._x = Stage.visibleRect.x + BookMenu.NOTE_X_OFFSET;
				Slot_mc._y = Stage.visibleRect.y + BookMenu.NOTE_Y_OFFSET;
			} else {
				Slot_mc._x = ReferenceText_mc._x;
				Slot_mc._y = ReferenceText_mc._y;
			}
			Slot_mc.createEmptyMovieClip("Ink_mc", Slot_mc.getNextHighestDepth());
			Slot_mc._visible = false;
			Slots.push(Slot_mc);
		}
	}

	function Log(astrMessage: String): Void
	{
		var api: Object = Native();
		if (api != undefined)
			api.Log(astrMessage);
	}
}
