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
	static var CARET_COLOR: Number = 0x000000;  // the writing cursor
	static var CARET_WIDTH: Number = 3;
	static var NOTE_X_OFFSET: Number = 20;
	static var NOTE_Y_OFFSET: Number = 10;
	static var SLOT_COUNT: Number = 4;
	static var INK_CROSS: String = "dbf:cross";  // crossed out (rough lines)
	static var INK_BLACK: String = "dbf:black";  // blacked out (ink bars)
	static var INK_COLOR: Number = 0x1E1712;
	static var BLACKOUT_COLOR: Number = 0x2B1F17;  // a warm iron-gall brown, not black
	static var BLACKOUT_ALPHA: Number = 0.85;      // how much of the paper the ink hides
	static var BLACKOUT_SIZE: Number = 0.8;        // letter height / line box height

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
	var iSelBegin: Number = -1;  // the last selection seen while writing (a click on an add-on's
	var iSelEnd: Number = -1;    // format bar takes the focus away from the page: SetFormat uses this)
	var iCheckAt: Number = -1;   // a character just formatted: watched for a second (log)
	var strCheck: String;
	var strCaret: String;      // where the writing cursor was drawn last
	var iCaretMoved: Number;   // when (getTimer)
	var iCheckFrames: Number = 0;
	var bEditInk: Boolean;   // the page being edited has crossed / blacked out text
	var bBooksCopies: Boolean;        // bold/italic use DBF_Books (vanilla book font active)
	var bHandwrittenCopies: Boolean;  // bold/italic use DBF_Handwritten
	var strBooksCopy: String;         // which: DBF_Books, or DBF_Books2... in a font patch with several
	var strHandwrittenCopy: String;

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
		strBooksCopy = "DBF_Books";
		strHandwrittenCopy = "DBF_Handwritten";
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
		// Our bold/italic copies match their font exactly: the one whose width is the mapped font's is
		// used (vanilla's, or one of a font patch's); none: a font without copies, bold/italic stay in
		// the player's font.
		var strBooks: String = MatchingCopy("$SkyrimBooks", "DBF_Books");
		var strHandwritten: String = MatchingCopy("$HandwrittenFont", "DBF_Handwritten");
		strBooksCopy = strBooks != "" ? strBooks : "DBF_Books";
		strHandwrittenCopy = strHandwritten != "" ? strHandwritten : "DBF_Handwritten";
		var iCopies: Number = api.OnBookOpen(astrText, abNote, strBooks != "", strHandwritten != "", strBooksCopy, strHandwrittenCopy);
		bBooksCopies = (iCopies & 1) != 0;
		bHandwrittenCopies = (iCopies & 2) != 0;
	}

	function TurnPage(aiDelta: Number): Boolean
	{
		var api: Object = Native();
		if (api == undefined)
			return false;
		var bValidTurn: Boolean = api.TurnPage(aiDelta);
		if (bValidTurn) {
			HidePicture(-1, false);  // pictures belong to the spread they were shown on
			RefreshSlots();
		}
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

	// Like the game's own: a page with nothing on it shows nothing (no empty clip drawn into the page
	// image; with one, some tome models showed a black right page). A picture counts as something.
	function ShowPageAtOffset(aiPageOffset: Number): Void
	{
		for (var i: Number = 0; i < Slots.length; i++) {
			var mc: MovieClip = Slots[i];
			mc._visible = (i == aiPageOffset);
		}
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
		iSelBegin = iSelEnd = Math.min(aiCaret, RealLength(tf));
		strCaret = "";
		iCaretMoved = 0;
		Slots[aiSlot].createEmptyMovieClip("dbfCaret", Slots[aiSlot].getNextHighestDepth());
		var watch: MovieClip = this.createEmptyMovieClip("dbfSelectionWatch", 9990);
		watch.onEnterFrame = function(): Void { menu.WatchSelection(); };
		return true;
	}

	// every frame while writing: remember the selection (it is gone once the focus leaves the page)
	function WatchSelection(): Void
	{
		if (iEditSlot < 0)
			return;
		if (iCheckAt >= 0) {
			// does what was just formatted stay so? (something redrawing the page would undo it)
			var strNow: String = DescribeFormat(Slots[iEditSlot].PageTextField, iCheckAt);
			if (strNow != strCheck) {
				Log("format check: character " + iCheckAt + " changed " + iCheckFrames + " frames after formatting: " + strCheck + " -> " + strNow);
				iCheckAt = -1;
			} else if (++iCheckFrames >= 60) {
				Log("format check: character " + iCheckAt + " still " + strNow + " a second later");
				iCheckAt = -1;
			}
		}
		var iBegin: Number = Selection.getBeginIndex();
		if (iBegin >= 0) {
			iSelBegin = iBegin;
			iSelEnd = Selection.getEndIndex();
		}
		DrawCaret(iBegin >= 0 && iSelBegin == iSelEnd ? iBegin : -1);
	}

	// The writing cursor: a thick black bar over Flash's own hairline. It pulses, and stays solid for a
	// moment after each move. aiAt -1: none (a selection, or the focus is elsewhere).
	function DrawCaret(aiAt: Number): Void
	{
		var bar: MovieClip = Slots[iEditSlot]["dbfCaret"];
		var tf: TextField = Slots[iEditSlot].PageTextField;
		if (bar == undefined)
			return;
		if (aiAt < 0) {
			bar._visible = false;
			strCaret = "";
			return;
		}
		var iLine: Number = LineOfChar(tf, aiAt);
		var iStart: Number = tf.getLineOffset(iLine);
		var iTop: Number = 2;  // the gutter
		for (var i: Number = 0; i < iLine; i++) {
			var above: Object = tf.getLineMetrics(i);
			iTop += above.ascent + above.descent + above.leading;
		}
		var metrics: Object = tf.getLineMetrics(iLine);
		var iHeight: Number = metrics.ascent + metrics.descent;
		var iX: Number;
		var after: Object = tf.getCharBoundaries(aiAt);
		var before: Object = aiAt > iStart ? tf.getCharBoundaries(aiAt - 1) : undefined;
		if (before != undefined && tf.text.charCodeAt(aiAt - 1) == 13) {
			iTop += iHeight + metrics.leading;  // the empty line after the last one
			before = undefined;
			after = undefined;
		}
		if (before != undefined)
			iX = before.x + before.width + AlignShift(tf, iLine);
		else if (after != undefined && after.width > 0 && tf.text.charCodeAt(aiAt) != 13)
			iX = after.x + AlignShift(tf, iLine);
		else {
			// an empty line: where its alignment starts
			var strAlign: String = (aiAt < tf.length ? tf.getTextFormat(aiAt, aiAt + 1) : tf.getNewTextFormat()).align;
			iX = strAlign == "center" ? tf._width / 2 : (strAlign == "right" ? tf._width - 2 : 2);
		}
		if (isNaN(iX) || isNaN(iTop) || !(iHeight > 0)) {
			bar._visible = false;  // Flash's own is still there
			return;
		}
		var strNow: String = Math.round(iX * 10) + "," + Math.round(iTop * 10) + "," + Math.round(iHeight);
		if (strNow != strCaret) {
			strCaret = strNow;
			iCaretMoved = getTimer();
			bar.clear();
			bar.beginFill(BookMenu.CARET_COLOR, 100);
			bar.moveTo(0, 0);
			bar.lineTo(BookMenu.CARET_WIDTH, 0);
			bar.lineTo(BookMenu.CARET_WIDTH, iHeight);
			bar.lineTo(0, iHeight);
			bar.lineTo(0, 0);
			bar.endFill();
			bar._x = tf._x + iX - BookMenu.CARET_WIDTH / 2;
			bar._y = tf._y + iTop;
		}
		bar._visible = true;
		bar._alpha = (getTimer() - iCaretMoved) % 1000 < 650 ? 100 : 25;
	}

	function DescribeFormat(tf: TextField, i: Number): String
	{
		if (i < 0 || i >= tf.length)
			return "(no character " + i + ")";
		var f: TextFormat = tf.getTextFormat(i, i + 1);
		return "'" + tf.text.charAt(i) + "' font " + f.font + " size " + f.size + " color " + Number(f.color).toString(16) + (f.bold ? " bold" : "") +
			(f.italic ? " italic" : "") + (f.underline ? " underline" : "") + (f.url != undefined && f.url != "" ? " " + f.url : "");
	}

	// after a format: what the first character now is, watched for a second
	function ReportFormat(tf: TextField, astrWhat: String, iBegin: Number, iEnd: Number): Void
	{
		if (iEnd > iBegin) {
			iCheckAt = iBegin;
			strCheck = DescribeFormat(tf, iBegin);
			iCheckFrames = 0;
			Log("format " + astrWhat + " on characters " + iBegin + "-" + iEnd + ": now " + strCheck + " (field " + tf._name + ", embedFonts " +
				tf.embedFonts + ", html " + tf.html + ")");
		} else {
			var f: TextFormat = tf.getNewTextFormat();
			Log("format " + astrWhat + ": no selection, for what is typed next: font " + f.font + " size " + f.size + " color " + Number(f.color).toString(16) +
				(f.bold ? " bold" : "") + (f.italic ? " italic" : ""));
		}
	}

	// the selection to format: the live one, else the last one seen (the focus is given back to the page)
	function FormatRange(tf: TextField): Array
	{
		var iBegin: Number = Selection.getBeginIndex();
		var iEnd: Number = Selection.getEndIndex();
		if (iBegin >= 0)
			return [iBegin, iEnd];
		if (iSelBegin < 0)
			return [-1, -1];
		var iReal: Number = RealLength(tf);
		iBegin = Math.min(iSelBegin, iReal);
		iEnd = Math.min(iSelEnd, iReal);
		Selection.setFocus(tf);
		Selection.setSelection(iBegin, iEnd);
		Log("format: the page had lost the focus; the selection " + iBegin + "-" + iEnd + " was given back");
		return [iBegin, iEnd];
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

	/* ---------------------------------------------------------------- mouse */

	// A point on a page (afU, afV: 0..1 across slot aiSlot's text field, as the game maps the field
	// onto the page) -> the caret position nearest to it in that slot's text, in Flash characters.
	// abLog: write the coordinates to the log (calibration).
	// abChar: the character under the point instead (no rounding to the nearer side of it).
	// The page shows the stage's visible rectangle (avX, avY, avW, avH: read from GFx by the plugin), not
	// just the text field: the point is found on the stage first, then in the field (as Sketching does).
	// avW 0: not known, the field is taken to fill the page.
	function CharAtPoint(aiSlot: Number, afU: Number, afV: Number, abLog: Boolean, abChar: Boolean, avX: Number, avY: Number, avW: Number, avH: Number): Number
	{
		var mc: MovieClip = Slots[aiSlot];
		if (mc == undefined)
			return -1;
		var tf: TextField = mc.PageTextField;
		var lx: Number = afU * tf._width;
		var ly: Number = afV * iMaxPageHeight;  // the page's height (the field's own)
		if (avW > 0 && avH > 0) {
			var pt: Object = { x: avX + afU * avW, y: avY + afV * avH };
			mc.globalToLocal(pt);
			var ox: Number = lx, oy: Number = ly;
			lx = (pt.x - tf._x) * 100 / tf._xscale;
			ly = (pt.y - tf._y) * 100 / tf._yscale;
			if (abLog)
				Log("mouse: stage shown " + avX + "," + avY + " " + avW + "x" + avH + "; the point moves by " + (lx - ox) + "," + (ly - oy));
		}
		var iCaret: Number = abChar ? tf.getCharIndexAtPoint(lx, ly) : NearestCaret(tf, lx, ly, aiSlot == iEditSlot ? RealLength(tf) : tf.length);
		if (iCaret == undefined)
			iCaret = -1;
		if (abLog)
			Log("mouse: slot " + aiSlot + " field (" + afU + ", " + afV + ") size (" + tf._width + ", " + tf._height + ") -> point (" + lx + ", " + ly + ") caret " + iCaret);
		return iCaret;
	}

	function NearestCaret(tf: TextField, lx: Number, ly: Number, aiLength: Number): Number
	{
		if (aiLength <= 0 || ly < 0)
			return 0;
		var iLine: Number = tf.getLineIndexAtPoint(lx, ly);
		if (iLine == undefined || iLine < 0)
			return aiLength;  // below the last line
		var iStart: Number = tf.getLineOffset(iLine);
		var iEnd: Number = Math.min(LineEnd(tf, iLine), aiLength);
		var iChar: Number = tf.getCharIndexAtPoint(lx, ly);
		if (iChar == undefined || iChar < 0) {
			// left or right of the line's text
			var first: Object = tf.getCharBoundaries(iStart);
			return (first != undefined && lx < first.x) ? iStart : iEnd;
		}
		var b: Object = tf.getCharBoundaries(iChar);
		if (b != undefined && lx > b.x + b.width / 2)
			iChar++;
		return Math.max(iStart, Math.min(iChar, iEnd));
	}

	// mouse drag in the edit field: selection from aiAnchor to aiCaret (the caret ends at aiCaret)
	function SelectRange(aiAnchor: Number, aiCaret: Number): Void
	{
		if (iEditSlot < 0)
			return;
		var iLen: Number = RealLength(Slots[iEditSlot].PageTextField);
		iAnchor = Math.min(aiAnchor, iLen);
		Selection.setSelection(iAnchor, Math.min(aiCaret, iLen));
	}

	// double-click in the edit field: selects the word at aiAt
	function SelectWord(aiAt: Number): Void
	{
		if (iEditSlot < 0)
			return;
		var tf: TextField = Slots[iEditSlot].PageTextField;
		var strText: String = tf.text;
		var iLen: Number = RealLength(tf);
		var iBegin: Number = Math.min(aiAt, iLen);
		var iEnd: Number = iBegin;
		if (iBegin < iLen && !IsWordChar(strText.charCodeAt(iBegin)) && iBegin > 0 && IsWordChar(strText.charCodeAt(iBegin - 1)))
			iBegin--;  // just after a word: that word
		while (iBegin > 0 && IsWordChar(strText.charCodeAt(iBegin - 1)))
			iBegin--;
		while (iEnd < iLen && IsWordChar(strText.charCodeAt(iEnd)))
			iEnd++;
		iAnchor = iBegin;
		Selection.setSelection(iBegin, iEnd);
	}

	function IsWordChar(aiCode: Number): Boolean
	{
		if (aiCode == undefined || isNaN(aiCode))
			return false;
		return aiCode > 32 && aiCode != 13 && aiCode != 10 && " .,;:!?\"()[]{}".indexOf(String.fromCharCode(aiCode)) < 0;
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
		Slots[iEditSlot]["dbfCaret"].removeMovieClip();
		Selection.setFocus(null);
		iEditSlot = -1;
		iSelBegin = iSelEnd = -1;
		this["dbfSelectionWatch"].removeMovieClip();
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
		var aRange: Array = FormatRange(tf);
		var iBegin: Number = aRange[0];
		var iEnd: Number = aRange[1];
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
			ReportFormat(tf, astrKind, iBegin, iEnd);
		} else {
			var typing: TextFormat = tf.getNewTextFormat();
			if (change.bold != undefined) typing.bold = change.bold;
			if (change.italic != undefined) typing.italic = change.italic;
			if (change.underline != undefined) typing.underline = change.underline;
			if (change.url != undefined) typing.url = change.url;
			if (bStyleOn)
				typing.font = StyledFont(typing.font);
			tf.setNewTextFormat(typing);
			ReportFormat(tf, astrKind, -1, -1);
		}
		OnFieldChanged(tf);  // bold or another font can make the page overflow
	}

	// API v9 (an add-on's format bar): font / size / color / align on the selection, else on what is
	// typed next (align: the caret's paragraph); the toggles go to ToggleFormat. true: applied.
	function SetFormat(astrKind: String, astrValue: String): Boolean
	{
		if (iEditSlot < 0)
			return false;
		if (astrKind == "bold" || astrKind == "italic" || astrKind == "underline" || astrKind == "cross" || astrKind == "black") {
			ToggleFormat(astrKind);
			return true;
		}
		var tf: TextField = Slots[iEditSlot].PageTextField;
		var change: TextFormat = new TextFormat();
		if (astrKind == "font")
			change.font = astrValue;
		else if (astrKind == "size") {
			var nSize: Number = Number(astrValue);
			if (isNaN(nSize) || nSize < 6 || nSize > 96)
				return false;
			change.size = nSize;
		} else if (astrKind == "color") {
			var nColor: Number = parseInt(astrValue, 16);
			if (isNaN(nColor))
				return false;
			change.color = nColor;
		} else if (astrKind == "align") {
			if (astrValue != "left" && astrValue != "center" && astrValue != "right" && astrValue != "justify")
				return false;
			change.align = astrValue;
		} else
			return false;

		var aRange: Array = FormatRange(tf);
		var iBegin: Number = aRange[0];
		var iEnd: Number = aRange[1];
		if (iBegin < 0)
			iBegin = iEnd = tf.text.length;
		if (iEnd > iBegin) {
			if (change.font != undefined) {
				// a bold / italic run keeps its styled copy of the font it gets
				var i: Number = iBegin;
				while (i < iEnd) {
					var run: TextFormat = tf.getTextFormat(i, i + 1);
					var j: Number = i + 1;
					while (j < iEnd && tf.getTextFormat(j, j + 1).font == run.font)
						j++;
					var runChange: TextFormat = new TextFormat();
					runChange.font = (run.bold == true || run.italic == true) ? StyledFont(astrValue) : astrValue;
					tf.setTextFormat(i, j, runChange);
					i = j;
				}
			} else
				tf.setTextFormat(iBegin, iEnd, change);
			Selection.setSelection(iBegin, iEnd);
		} else {
			if (change.align != undefined && tf.length > 0) {
				// the caret's paragraph
				var iAt: Number = Math.min(iBegin, tf.length - 1);
				tf.setTextFormat(iAt, iAt + 1, change);
				Selection.setSelection(iBegin, iBegin);
			}
			var typing: TextFormat = tf.getNewTextFormat();
			if (change.font != undefined) typing.font = (typing.bold == true || typing.italic == true) ? StyledFont(astrValue) : astrValue;
			if (change.size != undefined) typing.size = change.size;
			if (change.color != undefined) typing.color = change.color;
			if (change.align != undefined) typing.align = change.align;
			tf.setNewTextFormat(typing);
		}
		ReportFormat(tf, astrKind + "=" + astrValue, iBegin, iEnd);
		OnFieldChanged(tf);  // a bigger size or another font can make the page overflow
		return true;
	}

	// The font that has bold / italic copies for a vanilla book font (when they are in use).
	function StyledFont(astrFont: String): String
	{
		if (astrFont == "$HandwrittenFont" || astrFont == "$HandwrittenBold" || astrFont == "SkyrimBooks_Handwritten_Bold" || astrFont.indexOf("DBF_Handwritten") == 0)
			return bHandwrittenCopies ? strHandwrittenCopy : astrFont;
		if (astrFont == undefined || astrFont == null || astrFont == "" || astrFont == "$SkyrimBooks" || astrFont == "SkyrimBooks_Gaelic" || astrFont.indexOf("DBF_Books") == 0)
			return bBooksCopies ? strBooksCopy : astrFont;
		return astrFont;  // other fonts (Daedric, Dwemer...) have no copies: unchanged
	}

	// The copy (astrBase, astrBase + "2", "3"...: those this movie has) drawn as wide as astrFace; "": none.
	function MatchingCopy(astrFace: String, astrBase: String): String
	{
		var iFace: Number = TextWidth(astrFace);
		var iMissing: Number = TextWidth("DBF_NoSuchFont");  // what a face this movie lacks measures
		for (var i: Number = 1; i <= 16; i++) {
			var strCopy: String = i == 1 ? astrBase : astrBase + i;
			var iCopy: Number = TextWidth(strCopy);
			if (i > 1 && Math.abs(iCopy - iMissing) < 0.5)
				break;  // no more copies
			if (Math.abs(iFace - iCopy) < 0.5)
				return strCopy;
		}
		return "";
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
		// centred / right-aligned lines: Scaleform gives the character boxes as if the line were
		// left-aligned (the ink was drawn left of the words); moved to where the words are
		var shift: Number = AlignShift(tf, LineOfChar(tf, aiFrom));
		var x0: Number = tf._x + first.x + shift;
		var x1: Number = tf._x + last.x + last.width + shift;
		var top: Number = tf._y + Math.min(first.y, last.y);
		var h: Number = Math.max(first.height, last.height);
		if (x1 <= x0 || h <= 0)
			return;
		var step: Number = 9;
		var x: Number;
		var n: Number = aiFrom * 7;
		if (abBlack) {
			DrawBlackOut(ink, x0, x1, top, h, n);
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

	// How far a line's characters really are from where getCharBoundaries puts them: 0 for a left-aligned
	// line, or when the boxes already follow the alignment (then the first character is where the
	// alignment puts it).
	function AlignShift(tf: TextField, aiLine: Number): Number
	{
		var iStart: Number = tf.getLineOffset(aiLine);
		var strAlign: String = tf.getTextFormat(iStart, iStart + 1).align;
		if (strAlign != "center" && strAlign != "right")
			return 0;
		var iEnd: Number = LineEnd(tf, aiLine) - 1;  // the last character of the line (its newline excluded)
		while (iEnd > iStart && (tf.text.charCodeAt(iEnd) == 13 || tf.text.charCodeAt(iEnd) == 32))
			iEnd--;
		var first: Object = tf.getCharBoundaries(iStart);
		var last: Object = tf.getCharBoundaries(iEnd);
		if (first == undefined || last == undefined)
			return 0;
		var iWidth: Number = last.x + last.width - first.x;
		var iField: Number = tf._width * 100 / tf._xscale - 4;  // inside the 2-pixel gutters
		var iWant: Number = 2 + (strAlign == "center" ? (iField - iWidth) / 2 : iField - iWidth);
		var iShift: Number = iWant - first.x;
		return Math.abs(iShift) < 2 ? 0 : iShift;
	}

	// Scribbled out by hand: a dense dark core that swells and pinches along the words, tight
	// back-and-forth pen strokes over it (two passes, uneven darkness), angular ink blots on the edges,
	// hairline wisps curling out, three flicks trailing off the end and a short lead-in at the start.
	// Everything comes from aiSeed, so a redraw looks identical.
	function DrawBlackOut(ink: MovieClip, x0: Number, x1: Number, top: Number, h: Number, aiSeed: Number): Void
	{
		var n: Number = aiSeed;
		var mid: Number = top + h * 0.55;
		h *= BookMenu.BLACKOUT_SIZE;  // the line box is taller than the letters
		var L: Number = Math.max(1, x1 - x0);
		var slope: Number = Jitter(n + 1) * h * 0.3;
		var xs: Number = x0 - h * (0.12 + 0.15 * (Jitter(n + 2) + 0.5));
		var xe: Number = x1 + h * (0.15 + 0.25 * (Jitter(n + 3) + 0.5));
		var x: Number;
		var k: Number = 0;

		// 1. dense core
		var st: Number = h * 0.16;
		ink.lineStyle();
		ink.beginFill(BookMenu.BLACKOUT_COLOR, Fade(88));
		x = xs;
		ink.moveTo(x, InkCentre(n, x, x0, L, mid, slope, h));
		while (x < xe) {
			x += st;
			k++;
			ink.lineTo(x, InkCentre(n, x, x0, L, mid, slope, h) - InkHalf(n, x, x0, xs, xe, h) * (0.72 + Jitter(n + 300 + k) * 0.25));
		}
		x = xe;
		ink.lineTo(x, InkCentre(n, x, x0, L, mid, slope, h));
		while (x > xs) {
			x -= st;
			k++;
			ink.lineTo(x, InkCentre(n, x, x0, L, mid, slope, h) + InkHalf(n, x, x0, xs, xe, h) * (0.72 + Jitter(n + 300 + k) * 0.25));
		}
		ink.endFill();

		// 2. tight back-and-forth pen strokes (two passes)
		for (var p: Number = 0; p < 2; p++) {
			x = xs + h * 0.05 * p;
			var up: Boolean = (p == 0);
			k = 0;
			var amp: Number = 1.0 - p * 0.12;
			var px: Number = x;
			var py: Number = InkCentre(n, x, x0, L, mid, slope, h) + (up ? -1 : 1) * InkHalf(n, x, x0, xs, xe, h) * amp;
			ink.lineStyle(h * 0.12, BookMenu.BLACKOUT_COLOR, Fade(90));
			ink.moveTo(px, py);
			while (x < xe) {
				k++;
				x = Math.min(xe, x + h * (0.11 + 0.07 * (Jitter(n + 500 + p * 97 + k) + 0.5)));
				up = !up;
				if (k % 5 == 0) {
					ink.lineStyle(h * (0.09 + 0.07 * (Jitter(n + 650 + k) + 0.5)), BookMenu.BLACKOUT_COLOR, Fade(72 + (Jitter(n + 600 + p * 31 + k) + 0.5) * 26));
					ink.moveTo(px, py);
				}
				var r: Number = InkHalf(n, x, x0, xs, xe, h) * amp * (0.88 + Jitter(n + 700 + p * 53 + k) * 0.45);
				px = x + Jitter(n + 750 + k) * h * 0.06;
				py = InkCentre(n, x, x0, L, mid, slope, h) + (up ? -r : r);
				ink.lineTo(px, py);
			}
		}

		// 3. blots on the edges
		var nb: Number = Math.floor(L / (h * 0.9)) + 2;
		for (var b: Number = 0; b < nb; b++) {
			var bx: Number = xs + (Jitter(n + 800 + b) + 0.5) * (xe - xs);
			var side: Number = Jitter(n + 820 + b) < 0 ? -1 : 1;
			var by: Number = InkCentre(n, bx, x0, L, mid, slope, h) + side * InkHalf(n, bx, x0, xs, xe, h) * (0.85 + (Jitter(n + 840 + b) + 0.5) * 0.35);
			var R: Number = h * (0.07 + 0.16 * (Jitter(n + 860 + b) + 0.5));
			ink.lineStyle();
			ink.beginFill(BookMenu.BLACKOUT_COLOR, Fade(85));
			for (var q: Number = 0; q <= 7; q++) {
				var ang: Number = q / 7 * 2 * Math.PI;
				var rr: Number = R * (0.6 + (Jitter(n + 900 + b * 11 + (q % 7)) + 0.5) * 0.8);
				if (q == 0)
					ink.moveTo(bx + Math.cos(ang) * rr * 1.3, by + Math.sin(ang) * rr);
				else
					ink.lineTo(bx + Math.cos(ang) * rr * 1.3, by + Math.sin(ang) * rr);
			}
			ink.endFill();
		}

		// 4. hairline wisps out of the edges
		var nw: Number = 2 + Math.floor((Jitter(n + 1000) + 0.5) * 3);
		for (var w: Number = 0; w < nw; w++) {
			var wx: Number = xs + (Jitter(n + 1010 + w) + 0.5) * (xe - xs);
			var ws: Number = Jitter(n + 1020 + w) < 0 ? -1 : 1;
			var wy: Number = InkCentre(n, wx, x0, L, mid, slope, h) + ws * InkHalf(n, wx, x0, xs, xe, h) * 0.8;
			var ln: Number = h * (0.25 + (Jitter(n + 1030 + w) + 0.5) * 0.45);
			var dirx: Number = Jitter(n + 1040 + w) * 1.6;
			ink.lineStyle(Math.max(1, h * (0.035 + 0.03 * (Jitter(n + 1050 + w) + 0.5))), BookMenu.BLACKOUT_COLOR, Fade(70));
			ink.moveTo(wx, wy);
			ink.curveTo(wx + dirx * ln * 0.5, wy + ws * ln * 0.9, wx + dirx * ln, wy + ws * ln * (0.6 + Jitter(n + 1060 + w) * 0.4));
		}

		// 5. flicks trailing off the end
		var ey: Number = InkCentre(n, xe, x0, L, mid, slope, h);
		var tl: Number = h * (0.5 + (Jitter(n + 1100) + 0.5) * 1.0);
		var tdy: Number = Jitter(n + 1110) * h * 0.7;
		for (var t: Number = 0; t < 3; t++) {
			var sy: Number = ey + Jitter(n + 1120 + t) * h * 0.4;
			ink.lineStyle(h * (0.10 - t * 0.03), BookMenu.BLACKOUT_COLOR, Fade(85 - t * 12));
			ink.moveTo(xe - h * 0.3, sy);
			ink.curveTo(xe + tl * 0.5, sy + tdy * 0.3, xe + tl * (1 - t * 0.25), sy + tdy);
		}
		// and a short lead-in at the start
		var ly: Number = InkCentre(n, xs, x0, L, mid, slope, h) + Jitter(n + 1200) * h * 0.3;
		ink.lineStyle(h * 0.06, BookMenu.BLACKOUT_COLOR, Fade(75));
		ink.moveTo(xs + h * 0.3, ly);
		ink.curveTo(xs - h * 0.15, ly + Jitter(n + 1210) * h * 0.3, xs - h * (0.2 + (Jitter(n + 1220) + 0.5) * 0.4), ly + Jitter(n + 1230) * h * 0.5);
		ink.lineStyle();
	}

	// ink strength: see-through, so the paper shows and overlapping strokes build up unevenly
	function Fade(aiAlpha: Number): Number
	{
		return aiAlpha * BookMenu.BLACKOUT_ALPHA;
	}

	// the smear's centre line: tilted a little and wandering
	function InkCentre(n: Number, x: Number, x0: Number, L: Number, mid: Number, slope: Number, h: Number): Number
	{
		return mid + slope * (x - x0) / L + Noise(n + 100, (x - x0) / (h * 1.7)) * h * 0.32;
	}

	// the smear's half thickness: swells and pinches, tapers at both ends
	function InkHalf(n: Number, x: Number, x0: Number, xs: Number, xe: Number, h: Number): Number
	{
		var w: Number = h * (0.40 + Noise(n + 200, (x - x0) / (h * 0.9)) * 0.38 + Noise(n + 250, (x - x0) / (h * 0.35)) * 0.10);
		var t: Number = Math.max(0.12, Math.min(1, Math.min((x - xs) / (h * 0.45), (xe - x) / (h * 0.6))));
		return w * Math.sqrt(t);
	}

	// smooth noise in [-0.5, 0.5]: Jitter values at whole steps, eased between them
	function Noise(aiSeed: Number, t: Number): Number
	{
		var i: Number = Math.floor(t);
		var f: Number = t - i;
		f = f * f * (3 - 2 * f);
		var a: Number = Jitter(aiSeed + i * 13.1);
		return a + (Jitter(aiSeed + (i + 1) * 13.1) - a) * f;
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

	/* ---------------------------------------------------------------- page pictures (API v3) */

	// Shows an image (astrImage "img://...", afW x afH pixels) fitted into slot aiSlot's page, over its
	// text, with letters in marked spots: astrMarks "x,y,w,h,code;..." in the image's pixels, written
	// in astrFont / aiColor. abBackdrop: on a sheet of paper with a shadow (a note laid on the page).
	function ShowPicture(aiSlot: Number, astrImage: String, afW: Number, afH: Number, astrMarks: String, astrFont: String,
		aiColor: Number, abBackdrop: Boolean): Boolean
	{
		var mc: MovieClip = Slots[aiSlot];
		if (mc == undefined || afW <= 0 || afH <= 0)
			return false;
		// a sheet slides in the first time; shown again (new letters), it just stays
		var bSlideIn: Boolean = abBackdrop && !HasPicture(aiSlot);
		HidePicture(aiSlot, false);
		var page: TextField = mc.PageTextField;
		var fPageW: Number = page._width;
		var fPageH: Number = bNote ? Stage.visibleRect.height - 2 * BookMenu.NOTE_Y_OFFSET : iMaxPageHeight;
		var fPad: Number = abBackdrop ? 10 : 0;
		var s: Number = Math.min((fPageW - 2 * fPad) / afW, (fPageH - 2 * fPad) / afH);
		var dw: Number = Math.floor(afW * s);
		var dh: Number = Math.floor(afH * s);

		var pic: MovieClip = mc.createEmptyMovieClip("Picture_mc", mc.getNextHighestDepth());
		pic._x = page._x + (fPageW - dw) / 2;
		pic._y = page._y + Math.max(0, (fPageH - dh) / 2);
		if (abBackdrop) {
			var bx: Number = -fPad;
			var by: Number = -fPad;
			var bw: Number = dw + 2 * fPad;
			var bh: Number = dh + 2 * fPad;
			pic.beginFill(0x000000, 22);  // shadow
			pic.moveTo(bx + 5, by + 6);
			pic.lineTo(bx + bw + 5, by + 6);
			pic.lineTo(bx + bw + 5, by + bh + 6);
			pic.lineTo(bx + 5, by + bh + 6);
			pic.lineTo(bx + 5, by + 6);
			pic.endFill();
			pic.lineStyle(1, 0x8A7350, 70);
			pic.beginFill(0xE9DDBF, 100);  // the sheet
			pic.moveTo(bx, by);
			pic.lineTo(bx + bw, by + 1);
			pic.lineTo(bx + bw - 1, by + bh);
			pic.lineTo(bx + 1, by + bh - 1);
			pic.lineTo(bx, by);
			pic.endFill();
		}

		// the image: a text field holding one <img> (the game loads img:// textures for text fields)
		pic.createTextField("Image_tf", pic.getNextHighestDepth(), 0, 0, dw + 8, dh + 8);
		var img: TextField = pic.Image_tf;
		img.html = true;
		img.multiline = false;
		img.selectable = false;
		// "base|layer@x,y,w,h|...": the base fills the picture, each layer goes into its rectangle (picture pixels)
		var aImages: Array = astrImage.split("|");
		img.htmlText = "<img src='" + aImages[0] + "' width='" + dw + "' height='" + dh + "'>";
		var box: Object = img.getCharBoundaries(0);  // where the field put it (a gutter of a few pixels)
		var ox: Number = box != undefined && box.x != undefined ? box.x : 2;
		var oy: Number = box != undefined && box.y != undefined ? box.y : 2;
		img._x = -ox;
		img._y = -oy;
		for (var j: Number = 1; j < aImages.length; j++) {
			var aLayer: Array = aImages[j].split("@");
			if (aLayer.length < 2)
				continue;
			var aRect: Array = aLayer[1].split(",");
			var lw: Number = Math.floor(Number(aRect[2]) * s);
			var lh: Number = Math.floor(Number(aRect[3]) * s);
			pic.createTextField("Layer" + j, pic.getNextHighestDepth(), 0, 0, lw + 8, lh + 8);
			var layer: TextField = pic["Layer" + j];
			layer.html = true;
			layer.multiline = false;
			layer.selectable = false;
			layer.htmlText = "<img src='" + aLayer[0] + "' width='" + lw + "' height='" + lh + "'>";
			layer._x = Number(aRect[0]) * s - ox;
			layer._y = Number(aRect[1]) * s - oy;
		}

		// marks: "x,y,w,h,letter[,font,colour];" - font: an index into astrFont ("a|b|..."), colour: decimal (-1: aiColor)
		var aFonts: Array = astrFont.split("|");
		var aMarks: Array = astrMarks.length > 0 ? astrMarks.split(";") : [];
		var n: Number = 0;
		for (var i: Number = 0; i < aMarks.length; i++) {
			var a: Array = aMarks[i].split(",");
			if (a.length < 5)
				continue;
			var strFont: String = a.length > 5 && aFonts[Number(a[5])] != undefined ? aFonts[Number(a[5])] : aFonts[0];
			var iColor: Number = a.length > 6 && Number(a[6]) >= 0 ? Number(a[6]) : aiColor;
			DrawMark(pic, "Mark" + n++, Number(a[0]) * s, Number(a[1]) * s, Number(a[2]) * s, Number(a[3]) * s, String.fromCharCode(Number(a[4])),
				strFont, iColor);
		}
		Log("picture on slot " + aiSlot + ": " + dw + "x" + dh + " at " + Math.round(pic._x) + "," + Math.round(pic._y) + " (image offset " + ox + "," + oy +
			"), " + n + " letters" + (bSlideIn ? ", sliding in" : ""));
		pic.bShown = true;
		if (bSlideIn)
			Slide(pic, true);
		return true;
	}

	// One letter centred in its spot (x, y, w, h: picture coordinates).
	function DrawMark(pic: MovieClip, astrName: String, x: Number, y: Number, w: Number, h: Number, astrLetter: String, astrFont: String,
		aiColor: Number): Void
	{
		var iSize: Number = Math.max(8, Math.round(h * 1.45));
		pic.createTextField(astrName, pic.getNextHighestDepth(), 0, 0, w + 40, h * 3);
		var tf: TextField = pic[astrName];
		tf.embedFonts = true;
		tf.html = true;
		tf.multiline = false;
		tf.selectable = false;
		tf.autoSize = "left";
		tf.htmlText = "<font face='" + astrFont + "' size='" + iSize + "' color='#" + Hex6(aiColor) + "'>" + astrLetter + "</font>";
		var m: Object = tf.getLineMetrics(0);
		var fAscent: Number = m != undefined ? m.ascent : iSize * 0.8;
		// a capital's middle sits about a third of the size above the baseline
		tf._x = x + w / 2 - tf.textWidth / 2 - 2;
		tf._y = y + h / 2 - (2 + fAscent - iSize * 0.34);
	}

	function Hex6(aiColor: Number): String
	{
		var s: String = aiColor.toString(16);
		while (s.length < 6)
			s = "0" + s;
		return s;
	}

	// abAnimate: a sheet slides away first (the codex key); otherwise it is gone at once.
	function HidePicture(aiSlot: Number, abAnimate: Boolean): Void
	{
		for (var i: Number = 0; i < Slots.length; i++) {
			if (aiSlot >= 0 && aiSlot != i)
				continue;
			var pic: MovieClip = Slots[i]["Picture_mc"];
			if (pic == undefined)
				continue;
			pic.bShown = false;
			if (abAnimate && pic.fRestY != undefined)
				Slide(pic, false);
			else
				pic.removeMovieClip();
		}
	}

	function HasPicture(aiSlot: Number): Boolean
	{
		var pic: MovieClip = Slots[aiSlot]["Picture_mc"];
		var bShown: Boolean = pic != undefined && pic.bShown == true;
		return bShown;
	}

	// A sheet laid down on the page (from a little below, turning slightly) or picked up again.
	function Slide(pic: MovieClip, abIn: Boolean): Void
	{
		if (pic.fRestY == undefined) {
			pic.fRestY = pic._y;
			pic.fRestX = pic._x;
		}
		var iFrames: Number = 9;
		var iFrame: Number = 0;
		pic.onEnterFrame = function(): Void {
			iFrame++;
			var t: Number = Math.min(1, iFrame / iFrames);
			var e: Number = 1 - (1 - t) * (1 - t);  // ease out
			var k: Number = abIn ? 1 - e : e;       // 1: away, 0: resting
			this._y = this.fRestY + 70 * k;
			this._x = this.fRestX + 12 * k;
			this._rotation = 5 * k;
			this._alpha = 100 * (1 - k);
			if (t >= 1) {
				delete this.onEnterFrame;
				if (!abIn)
					this.removeMovieClip();
			}
		};
		pic.onEnterFrame();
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
