// Compile-only declaration of the vanilla Scaleform class, so MTASC can type-check BookMenu.as.
// It is never shipped: build-swf.ps1 splices only __Packages.BookMenu into vanilla book.swf,
// which keeps the real gfx.io.GameDelegate.
intrinsic class gfx.io.GameDelegate
{
	static function addCallBack(methodName: String, scope: Object, callBack: String): Void;
	static function call(methodName: String, params: Array, scope: Object, callBack: String): Void;
}
