// 領域切り抜き for AviUtl2 - 専用設定ウィンドウ
// 作りはパペット変形 for AviUtl2 の専用ウィンドウ、操作は YMM4 版の編集キャンバスと同じ
#include "editor.h"

#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ac {

namespace G = Gdiplus;
void updateKeyboardHook();

namespace {

const wchar_t* const kClassName = L"AreaCutEditorWindow";

// ---- 色 (パペット変形と同じ) ----
const G::Color kBg(255, 32, 32, 32);
const G::Color kPanel(255, 38, 38, 38);
const G::Color kBorder(255, 72, 72, 72);
const G::Color kText(255, 228, 228, 228);
const G::Color kTextDim(255, 150, 150, 150);
const G::Color kBar(255, 74, 74, 74);
const G::Color kBarSide(255, 60, 60, 60);
const G::Color kChk1(255, 60, 60, 60);
const G::Color kChk2(255, 48, 48, 48);
const G::Color kToggleOn(255, 52, 132, 246);
const G::Color kToggleOff(255, 90, 90, 90);
const G::Color kScroll(160, 140, 140, 140);
const G::Color kRed(255, 239, 68, 68);
const G::Color kErase(80, 239, 68, 68);     // 消える部分 (YMM4 版と同じ α 80)
const G::Color kGhost(140, 239, 68, 68);    // 点が増える位置
const G::Color kButtonOn(255, 58, 82, 106);  // 「＋」を押している間

constexpr double kPointRadius = 4.5, kHoverBonus = 2, kRingGap = 3.5;
constexpr double kZoomMinRel = 0.25, kZoomMaxRel = 64;  // 画像全体が入る大きさに対する倍率
constexpr int kDisabledAlpha = 110;
constexpr size_t kMaxUndo = 100;

// ---- 値の欄 ----
enum Field { F_Invert, F_Enabled, F_X, F_Y, F_Count };
struct FieldMeta {
	const wchar_t* label;
	const wchar_t* unit;
	double min, max;
	int decimals;
	double dragRate, step;
};
const FieldMeta kFields[F_Count] = {
	{ L"領域反転", L"", 0, 1, 0, 0, 0 },
	{ L"有効", L"", 0, 1, 0, 0, 0 },
	{ L"X", L"px", -100000, 100000, 1, 1.0, 1.0 },
	{ L"Y", L"px", -100000, 100000, 1, 1.0, 1.0 },
};

enum class WType { Toggle, Number, Label, Header };
struct Widget {
	WType type;
	RECT rc{};
	Field field = F_Count;
	std::wstring text;
	int id = 0;  // -1 = 注意表示
	RECT rcMinus{}, rcPlus{}, rcValue{};
};

inline bool inRect(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline G::RectF toRectF(const RECT& r) { return G::RectF((G::REAL)r.left, (G::REAL)r.top, (G::REAL)(r.right - r.left), (G::REAL)(r.bottom - r.top)); }

double dpiScale(HWND hwnd) {
	using Fn = UINT(WINAPI*)(HWND);
	static Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
	const UINT dpi = fn && hwnd ? fn(hwnd) : 96;
	return dpi ? dpi / 96.0 : 1.0;
}

void addRoundRect(G::GraphicsPath& path, const G::RectF& r, float rad) {
	const float d = rad * 2;
	if (d <= 0.5f) {
		path.AddRectangle(r);
		return;
	}
	path.AddArc(r.X, r.Y, d, d, 180, 90);
	path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
	path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
	path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
	path.CloseFigure();
}

void fillRound(G::Graphics& g, const RECT& rc, float rad, const G::Color& c) {
	G::GraphicsPath p;
	addRoundRect(p, toRectF(rc), rad);
	G::SolidBrush b(c);
	g.FillPath(&b, &p);
}

std::wstring formatValue(Field f, double v) {
	const FieldMeta& m = kFields[f];
	wchar_t buf[64];
	std::swprintf(buf, 64, L"%.*f %ls", m.decimals, v, m.unit);
	return buf;
}

class Editor;
std::map<int64_t, Editor*> g_editors;

// ===========================================================================
class Editor {
public:
	explicit Editor(const TargetRef& t) : target_(t) {}

	bool create();
	HWND hwnd() const { return hwnd_; }
	HWND editControl() const { return edit_; }
	void reload();
	void undo();
	void redo();

	static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK editProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
	LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

	// ---- データ ----
	bool commit();  // 本体に保存できたら true
	struct Snap {
		Doc doc;
		bool invert = false;
	};
	bool restoreDoc(const Snap& src);
	void requestImage();
	void takeImage();
	bool hasSel() const {
		return selRegion_ >= 0 && selRegion_ < (int)doc_.regions.size() && selPoint_ >= 0 && selPoint_ < (int)doc_.regions[selRegion_].points.size();
	}
	void validateSelection() {
		if (!hasSel()) selRegion_ = selPoint_ = -1;
	}
	double getField(Field f) const;
	void setField(Field f, double v);

	// ---- 編集 ----
	void toggleDrawing();
	void cancelDrawing();
	void finishDrawing();
	void minusButton();
	void rightClickPoint(int region, int point);
	void removePoint(int region, int point);

	// ---- 表示 ----
	void layout();
	void paint(HDC hdc);
	void paintCanvas(G::Graphics& g);
	void paintPanel(G::Graphics& g);
	void paintRegion(G::Graphics& g, int r, bool selected);
	void paintPoint(G::Graphics& g, G::PointF c, bool hover, bool selected, float extra = 0);
	void paintDrawing(G::Graphics& g);
	void paintHint(G::Graphics& g, const wchar_t* text);
	G::Region* eraseRegion();
	void fitView();
	G::PointF toScreen(double x, double y) const;
	void toImage(int sx, int sy, double& x, double& y) const;
	Rect imageRect() const;  // 画像全体 (画像がなければ仮の範囲)
	Rect rawContent() const;  // 画像と点を囲む四角 (ドラッグ中は固定)
	double fitZoom() const;
	void clampView();
	bool scrollVisible(bool horizontal) const;
	void scrollGeometry(bool horizontal, RECT& track, RECT& thumb, double& lo, double& hi) const;
	int canvasW() const { return std::max(1L, rcCanvas_.right - rcCanvas_.left); }
	int canvasH() const { return std::max(1L, rcCanvas_.bottom - rcCanvas_.top); }

	// ---- 当たり判定 ----
	enum class HitKind { None, Point, Line };
	struct Hit {
		HitKind kind = HitKind::None;
		int region = -1, point = -1;
		LineHit line;
	};
	Hit hitTest(int sx, int sy) const;
	bool sameHover(const Hit& a, const Hit& b) const;

	// ---- 操作 ----
	void onLButtonDown(int x, int y, bool dbl);
	void onMouseMove(int x, int y, WPARAM keys);
	void onLButtonUp();
	void onRButtonDown(int x, int y);
	void beginTextEdit(size_t widgetIndex);
	void endTextEdit(bool apply);
	void zoomAt(int sx, int sy, double factor);
	void endPointDrag();

	TargetRef target_;
	HWND hwnd_ = nullptr;
	HWND edit_ = nullptr;
	WNDPROC editOrigProc_ = nullptr;
	std::shared_ptr<CaptureSlot> capture_;

	Doc doc_;
	Doc committed_;  // 本体に保存済みの状態
	bool committedInvert_ = false;
	bool hasCommitted_ = false;
	std::vector<Snap> undoStack_, redoStack_;  // 1回の操作の前 (やり直しは後) の領域と領域反転
	bool undoing_ = false;
	bool found_ = false, loaded_ = false;
	bool invert_ = false;  // 「領域反転」(設定画面の項目と同じ値。ウィンドウでも切り替えられる)
	bool group_ = false;   // グループ制御に付けたエフェクト
	std::wstring status_;

	int selRegion_ = -1, selPoint_ = -1;
	std::optional<RegionDrawer> drawer_;
	bool drawCursorOn_ = false;
	double drawCursorX_ = 0, drawCursorY_ = 0;
	Hit hover_;

	// 変形前の画像 (グループ制御では配下のオブジェクトごと)
	struct ViewImage {
		std::unique_ptr<G::Bitmap> bmp;
		int w = 0, h = 0;
		Xform2D xf;
		int layer = 0;
	};
	std::vector<ViewImage> images_;
	uint64_t imageSerial_ = 0;
	double conL_ = -320, conT_ = -180, conR_ = 320, conB_ = 180;
	bool hasImageBounds_ = false;
	bool needFit_ = true;

	// 消える部分の図形 (領域・反転・画像の範囲が変わるまで使い回す)
	std::vector<uint8_t> eraseKey_;
	std::unique_ptr<G::Region> eraseRegion_;

	double zoom_ = 1.0, viewX_ = 0, viewY_ = 0;
	double s_ = 1.0;  // DPI 倍率

	RECT rcClient_{}, rcCanvas_{}, rcPanel_{}, rcAdd_{}, rcDel_{}, rcFit_{}, rcRefresh_{};
	std::vector<Widget> widgets_;

	enum class Drag { None, Point, Pan, Number, HScroll, VScroll } drag_ = Drag::None;
	bool dragInserted_ = false;  // 線のクリックで点を足した (動かさなくても保存する)
	std::optional<Rect> frozen_;
	size_t dragWidget_ = 0;
	double dragStartValue_ = 0;
	int dragStartX_ = 0, dragStartY_ = 0;
	double dragOffX_ = 0, dragOffY_ = 0;
	double dragViewX_ = 0, dragViewY_ = 0;
	bool dragMoved_ = false;
	bool pendingReload_ = false;
	size_t editingWidget_ = (size_t)-1;

	HDC memDC_ = nullptr;
	HBITMAP memBmp_ = nullptr;
	HGDIOBJ memOld_ = nullptr;
	int memW_ = 0, memH_ = 0;
	std::unique_ptr<G::FontFamily> family_;
};

// ---------------------------------------------------------------------------
bool Editor::create() {
	HWND owner = g_edit ? g_edit->get_host_app_window() : nullptr;
	hwnd_ = CreateWindowExW(0, kClassName, kEffectName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 640, 720, owner,
							nullptr, g_hinst, this);
	if (!hwnd_) return false;
	s_ = dpiScale(hwnd_);
	SetWindowPos(hwnd_, nullptr, 0, 0, (int)(640 * s_), (int)(720 * s_), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	// タイトルバーを暗い色に (Windows 10 20H1 以降)
	if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {
		using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
		if (auto fn = (Fn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute")) {
			BOOL on = TRUE;
			fn(hwnd_, 20, &on, sizeof(on));
		}
	}
	edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_CENTER | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_, nullptr, g_hinst, nullptr);
	SetWindowLongPtrW(edit_, GWLP_USERDATA, (LONG_PTR)this);
	editOrigProc_ = (WNDPROC)SetWindowLongPtrW(edit_, GWLP_WNDPROC, (LONG_PTR)&Editor::editProc);

	for (auto name : { L"Yu Gothic UI", L"Meiryo UI", L"MS UI Gothic" }) {
		auto f = std::make_unique<G::FontFamily>(name);
		if (f->GetLastStatus() == G::Ok) {
			family_ = std::move(f);
			break;
		}
	}
	if (!family_) family_.reset(G::FontFamily::GenericSansSerif()->Clone());
	if (HFONT hf = CreateFontW((int)(-13 * s_), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Yu Gothic UI")) {
		SendMessageW(edit_, WM_SETFONT, (WPARAM)hf, FALSE);
	}

	capture_ = std::make_shared<CaptureSlot>();
	capture_->notify = hwnd_;
	capture_->objectId = target_.objectId;
	setCaptureSlot(target_.effectId, capture_);

	reload();
	layout();
	ShowWindow(hwnd_, SW_SHOW);
	requestImage();
	return true;
}

// ---- データの読み込み ----
void Editor::reload() {
	if (!g_edit) return;
	EDIT_INFO info{};
	g_edit->get_edit_info(&info, sizeof(info));
	g_editFrame = info.frame;
	struct Ctx {
		Editor* self;
		EDIT_INFO info;
		bool found = false;
		Doc doc;
		bool hasData = false;
		bool invert = false;
		int layer = 0;
		int ordinal = 1;
	} ctx{ this, info };
	const bool called = g_edit->call_read_section_param(&ctx, [](void* p, EDIT_SECTION* e) {
		auto* c = (Ctx*)p;
		OBJECT_HANDLE obj = nullptr;
		EFFECT_HANDLE eff = nullptr;
		if (!findTarget(e, c->self->target_, c->info.layer_max, obj, eff)) return;
		c->found = true;
		c->hasData = readDoc(e, eff, c->doc);
		LPCSTR v = e->get_effect_item_value(eff, kItemInvert);
		c->invert = v && std::atoi(v) != 0;
		c->layer = e->get_object_layer_frame(obj).layer;
		c->ordinal = effectOrdinal(e, obj, eff);
	});
	if (!called) return;  // 出力中など。表示はそのまま
	found_ = ctx.found;
	if (!found_) {
		status_ = L"対象のエフェクトが見つかりません（削除されたか、別のシーンにあります）";
		InvalidateRect(hwnd_, nullptr, FALSE);
		return;
	}
	status_.clear();
	Doc d = ctx.hasData ? ctx.doc : Doc{};
	d.normalize();
	doc_ = std::move(d);
	invert_ = ctx.invert;
	loaded_ = true;
	// 本体側で変更された (自分の保存以外) 場合は、元に戻す・やり直しの記録を捨てる
	if (hasCommitted_ && (doc_ != committed_ || invert_ != committedInvert_)) {
		undoStack_.clear();
		redoStack_.clear();
	}
	committed_ = doc_;
	committedInvert_ = invert_;
	hasCommitted_ = true;
	validateSelection();
	hover_ = Hit{};
	wchar_t title[128];
	if (ctx.ordinal > 1) {
		std::swprintf(title, 128, L"%ls - レイヤー%d（%d番目）", kEffectName, ctx.layer + 1, ctx.ordinal);
	} else {
		std::swprintf(title, 128, L"%ls - レイヤー%d", kEffectName, ctx.layer + 1);
	}
	SetWindowTextW(hwnd_, title);
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---- データの保存 (1回の操作 = 1回の元に戻す) ----
bool Editor::commit() {
	if (!g_edit || !found_) return false;
	doc_.normalize();
	validateSelection();
	if (serialize(doc_).size() > kMaxBlob) {
		MessageBoxW(hwnd_, L"保存できるデータの容量を超えました。", kEffectName, MB_OK | MB_ICONWARNING);
		reload();
		return false;
	}
	struct Ctx {
		Editor* self;
		bool ok = false;
	} ctx{ this };
	const bool called = g_edit->call_edit_section_param(&ctx, [](void* p, EDIT_SECTION* e) {
		auto* c = (Ctx*)p;
		OBJECT_HANDLE obj = nullptr;
		EFFECT_HANDLE eff = nullptr;
		if (!findTarget(e, c->self->target_, e->info ? e->info->layer_max : 100, obj, eff)) return;
		c->ok = writeDoc(e, eff, c->self->doc_);
		if (c->ok && c->self->invert_ != c->self->committedInvert_) {
			c->ok = e->set_effect_item_value(eff, kItemInvert, c->self->invert_ ? "1" : "0");
		}
	});
	if (!called || !ctx.ok) {
		status_ = L"変更を保存できませんでした（再生中・出力中などは編集できません）";
		reload();
		return false;
	}
	if (!undoing_ && hasCommitted_ && (doc_ != committed_ || invert_ != committedInvert_)) {
		undoStack_.push_back(Snap{ committed_, committedInvert_ });
		if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
		redoStack_.clear();
	}
	committed_ = doc_;
	committedInvert_ = invert_;
	hasCommitted_ = true;
	return true;
}

void Editor::undo() {
	if (undoStack_.empty() || drag_ != Drag::None || !found_ || drawer_) return;
	if (edit_ && IsWindowVisible(edit_)) endTextEdit(false);
	const Snap before{ committed_, committedInvert_ };
	if (!restoreDoc(undoStack_.back())) return;
	undoStack_.pop_back();
	redoStack_.push_back(before);
}

void Editor::redo() {
	if (redoStack_.empty() || drag_ != Drag::None || !found_ || drawer_) return;
	if (edit_ && IsWindowVisible(edit_)) endTextEdit(false);
	const Snap before{ committed_, committedInvert_ };
	if (!restoreDoc(redoStack_.back())) return;
	redoStack_.pop_back();
	undoStack_.push_back(before);
	if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
}

bool Editor::restoreDoc(const Snap& src) {
	doc_ = src.doc;
	invert_ = src.invert;
	validateSelection();
	undoing_ = true;
	const bool ok = commit();
	undoing_ = false;
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
	return ok;
}

void Editor::requestImage() {
	if (!g_edit || !capture_) return;
	EDIT_INFO info{};
	g_edit->get_edit_info(&info, sizeof(info));
	struct Ctx {
		Editor* self;
		EDIT_INFO info;
		OBJECT_HANDLE obj = nullptr;
		int frame = 0;
		bool group = false;
	} ctx{ this, info };
	g_edit->call_read_section_param(&ctx, [](void* p, EDIT_SECTION* e) {
		auto* c = (Ctx*)p;
		EFFECT_HANDLE eff = nullptr;
		if (!findTarget(e, c->self->target_, c->info.layer_max, c->obj, eff)) return;
		const OBJECT_LAYER_FRAME lf = e->get_object_layer_frame(c->obj);
		c->frame = std::clamp(c->info.frame, lf.start, lf.end);
		// グループ制御かどうか (グループ制御そのものは画像を持たないので、シーン全体を描画させる)
		const int n = e->get_effect_list(c->obj, nullptr, 0);
		std::vector<EFFECT_HANDLE> list(std::max(n, 0));
		const int got = n > 0 ? e->get_effect_list(c->obj, list.data(), n) : 0;
		for (int i = 0; i < got; i++) {
			LPCWSTR name = e->get_effect_name(list[i]);
			if (name && std::wcscmp(name, L"グループ制御") == 0) c->group = true;
		}
	});
	if (!ctx.obj) return;
	if (group_ != ctx.group) {
		group_ = ctx.group;
		InvalidateRect(hwnd_, nullptr, FALSE);
	}
	capture_->requestedFrame = ctx.frame;
	if (ctx.group) {
		g_edit->rendering_scene_video(ctx.frame, nullptr, [](void*, int, const void*, int, int, int) {});
	} else {
		g_edit->rendering_object_video(ctx.obj, ctx.frame, true, nullptr, [](void*, int, const void*, int, int, int) {});
	}
}

void Editor::takeImage() {
	if (!capture_) return;
	std::vector<CapturedImage> list;
	{
		std::lock_guard<std::mutex> lk(capture_->m);
		if (capture_->serial == imageSerial_) return;
		imageSerial_ = capture_->serial;
		for (auto& kv : capture_->images) list.push_back(kv.second);
	}
	// レイヤーの小さい (奥の) ものから描く
	std::stable_sort(list.begin(), list.end(), [](const CapturedImage& a, const CapturedImage& b) { return a.layer < b.layer; });
	std::vector<ViewImage> imgs;
	double l = 1e300, t = 1e300, r = -1e300, btm = -1e300;
	for (auto& ci : list) {
		const int w = ci.w, h = ci.h;
		if (w <= 0 || h <= 0 || ci.pixels.size() < (size_t)w * h) continue;
		auto bmp = std::make_unique<G::Bitmap>(w, h, PixelFormat32bppPARGB);
		G::BitmapData bd;
		G::Rect rc(0, 0, w, h);
		if (bmp->LockBits(&rc, G::ImageLockModeWrite, PixelFormat32bppPARGB, &bd) != G::Ok) continue;
		for (int y = 0; y < h; y++) {
			auto* dst = (uint8_t*)bd.Scan0 + (size_t)y * bd.Stride;
			const PIXEL_RGBA* src = ci.pixels.data() + (size_t)y * w;
			for (int x = 0; x < w; x++) {
				const unsigned a = src[x].a;
				dst[x * 4 + 0] = (uint8_t)((src[x].b * a + 127) / 255);
				dst[x * 4 + 1] = (uint8_t)((src[x].g * a + 127) / 255);
				dst[x * 4 + 2] = (uint8_t)((src[x].r * a + 127) / 255);
				dst[x * 4 + 3] = (uint8_t)a;
			}
		}
		bmp->UnlockBits(&bd);
		ViewImage vi;
		vi.bmp = std::move(bmp);
		vi.w = w;
		vi.h = h;
		vi.xf = ci.xf;
		vi.layer = ci.layer;
		const Rect b = ci.xf.imageBounds(w, h);
		l = std::min(l, b.l);
		t = std::min(t, b.t);
		r = std::max(r, b.r);
		btm = std::max(btm, b.b);
		imgs.push_back(std::move(vi));
	}
	if (imgs.empty()) return;
	const bool sizeChanged = !hasImageBounds_ || std::fabs((r - l) - (conR_ - conL_)) > 0.5 || std::fabs((btm - t) - (conB_ - conT_)) > 0.5;
	images_ = std::move(imgs);
	conL_ = l;
	conR_ = r;
	conT_ = t;
	conB_ = btm;
	hasImageBounds_ = true;
	if (sizeChanged || needFit_) fitView();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

double Editor::getField(Field f) const {
	if (f == F_Invert) return invert_ ? 1 : 0;
	if (!hasSel()) return 0;
	const AreaRegion& r = doc_.regions[selRegion_];
	switch (f) {
		case F_Enabled: return r.enabled ? 1 : 0;
		case F_X: return r.points[selPoint_].x;
		case F_Y: return r.points[selPoint_].y;
		default: return 0;
	}
}

void Editor::setField(Field f, double v) {
	if (f == F_Invert) {
		invert_ = v != 0;
		return;
	}
	if (!hasSel()) return;
	const FieldMeta& m = kFields[f];
	v = std::clamp(v, m.min, m.max);
	const double q = std::pow(10.0, m.decimals);
	v = std::round(v * q) / q;
	AreaRegion& r = doc_.regions[selRegion_];
	switch (f) {
		case F_Enabled: r.enabled = v != 0; break;
		case F_X: r.points[selPoint_].x = (float)v; break;
		case F_Y: r.points[selPoint_].y = (float)v; break;
		default: break;
	}
}

// ---------------------------------------------------------------------------
// 編集
void Editor::toggleDrawing() {
	if (!found_ || !loaded_) return;
	if (drawer_) {
		cancelDrawing();
		return;
	}
	if (!canAddRegion((int)doc_.regions.size())) {
		MessageBeep(MB_OK);
		return;
	}
	drawer_.emplace();
	selRegion_ = selPoint_ = -1;
	hover_ = Hit{};
	SetFocus(hwnd_);
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::cancelDrawing() {
	if (!drawer_) return;
	drawer_.reset();
	drawCursorOn_ = false;
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::finishDrawing() {
	if (!drawer_) return;
	const Ring pts = drawer_->closed();
	drawer_.reset();
	drawCursorOn_ = false;
	if (canAddRegion((int)doc_.regions.size()) && (int)pts.size() >= kMinPoints) {
		AreaRegion r;
		for (auto& p : pts) r.points.push_back({ (float)p.x, (float)p.y });
		doc_.regions.push_back(std::move(r));
		selRegion_ = (int)doc_.regions.size() - 1;
		selPoint_ = (int)pts.size() - 1;  // 最後に置いた点を選ぶ
		commit();
	}
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::removePoint(int region, int point) {
	if (region < 0 || region >= (int)doc_.regions.size()) return;
	auto& pts = doc_.regions[region].points;
	if (point < 0 || point >= (int)pts.size()) return;
	// 選んでいた点か (確定の前に覚えておく)
	const bool wasSelected = selRegion_ == region && selPoint_ == point;
	pts.erase(pts.begin() + point);
	if (wasSelected) {
		selRegion_ = selPoint_ = -1;
	} else if (selRegion_ == region && selPoint_ > point) {
		selPoint_--;
	}
}

// 「－」: 点が 3 つより多ければその点、3 つ以下なら領域ごと
void Editor::minusButton() {
	if (!hasSel() || drawer_) return;
	const int n = (int)doc_.regions[selRegion_].points.size();
	if (onMinus(n) == DeleteAction::RemovePoint) {
		removePoint(selRegion_, selPoint_);
	} else {
		doc_.regions.erase(doc_.regions.begin() + selRegion_);
	}
	selRegion_ = selPoint_ = -1;
	commit();
	hover_ = Hit{};
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

// 点の右クリック: 点が 3 つより多ければその点、3 つ以下なら何もしない
void Editor::rightClickPoint(int region, int point) {
	if (region < 0 || region >= (int)doc_.regions.size()) return;
	if (onRightClick((int)doc_.regions[region].points.size()) != DeleteAction::RemovePoint) return;
	removePoint(region, point);
	commit();
	hover_ = Hit{};
	layout();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------------------
// 配置
void Editor::layout() {
	GetClientRect(hwnd_, &rcClient_);
	const int W = rcClient_.right, H = rcClient_.bottom;
	auto S = [this](double v) { return (int)std::lround(v * s_); };

	widgets_.clear();
	const int pad = S(8), rowH = S(28), labelW = S(92);
	std::vector<Widget> rows;
	auto addRow = [&](WType t, Field f, const std::wstring& text = L"") {
		Widget w;
		w.type = t;
		w.field = f;
		w.text = text;
		rows.push_back(w);
	};
	addRow(WType::Toggle, F_Invert);  // 領域反転は常に一番上に出す (設定画面の「領域反転」と同じ値)
	if (drawer_) {
		wchar_t b[96];
		std::swprintf(b, 96, L"領域を描いています（%d 点）", (int)drawer_->points().size());
		addRow(WType::Label, F_Count, b);
		addRow(WType::Label, F_Count, L"クリックで点を置き、最初の点のクリックかダブルクリックで閉じます（3 点から）");
		addRow(WType::Label, F_Count, L"右クリック・Esc・「＋」でやめます");
	} else if (hasSel()) {
		wchar_t b[96];
		std::swprintf(b, 96, L"領域%d ・ 点%d（全 %d 点）", selRegion_ + 1, selPoint_ + 1, (int)doc_.regions[selRegion_].points.size());
		addRow(WType::Header, F_Count, b);
		addRow(WType::Toggle, F_Enabled);
		addRow(WType::Number, F_X);
		addRow(WType::Number, F_Y);
	} else {
		wchar_t b[96];
		std::swprintf(b, 96, L"領域 %d / %d 個", (int)doc_.regions.size(), kMaxRegions);
		addRow(WType::Label, F_Count, b);
		addRow(WType::Label, F_Count, L"右上の「＋」を押して、画像の上をクリックで点を置くと領域になります");
		addRow(WType::Label, F_Count, L"点をクリックで選ぶと、ここで値を変えられます");
	}
	const int statusH = S(22);
	const int kReservedRows = 5;  // 領域反転と、点を選んだときの行数を常に確保する (キャンバスの大きさが変わらないように)
	const int panelH = pad + std::max(kReservedRows, (int)rows.size()) * rowH + pad + statusH;
	const int canvasBottom = std::max(S(160), H - panelH);
	rcCanvas_ = { 0, 0, W, canvasBottom };
	rcPanel_ = { 0, canvasBottom, W, H };
	const int bs = S(26), gap = S(4), m = S(6);
	rcRefresh_ = { rcCanvas_.right - m - bs, rcCanvas_.top + m, rcCanvas_.right - m, rcCanvas_.top + m + bs };
	rcFit_ = { rcRefresh_.left - gap - bs, rcRefresh_.top, rcRefresh_.left - gap, rcRefresh_.bottom };
	rcDel_ = { rcFit_.left - gap - bs, rcFit_.top, rcFit_.left - gap, rcFit_.bottom };
	rcAdd_ = { rcDel_.left - gap - bs, rcDel_.top, rcDel_.left - gap, rcDel_.bottom };

	int y = rcPanel_.top + pad;
	const int x0 = pad, x1 = W - pad;
	const int valL = x0 + labelW;
	for (auto& w : rows) {
		w.rc = { x0, y, x1, y + rowH - S(4) };
		if (w.type == WType::Number) {
			Widget lab;
			lab.type = WType::Label;
			lab.rc = { x0, y, valL, y + rowH - S(2) };
			lab.text = kFields[w.field].label;
			widgets_.push_back(lab);
			Widget b = w;
			b.rc = { valL, y + S(2), x1, y + rowH - S(4) };
			const int sq = b.rc.bottom - b.rc.top;
			b.rcMinus = { b.rc.left, b.rc.top, b.rc.left + sq, b.rc.bottom };
			b.rcPlus = { b.rc.right - sq, b.rc.top, b.rc.right, b.rc.bottom };
			b.rcValue = { b.rcMinus.right, b.rc.top, b.rcPlus.left, b.rc.bottom };
			widgets_.push_back(b);
		} else if (w.type == WType::Toggle) {
			Widget lab;
			lab.type = WType::Label;
			lab.rc = { x0, y, valL, y + rowH - S(2) };
			lab.text = kFields[w.field].label;
			widgets_.push_back(lab);
			Widget t = w;
			t.rc = { valL, y + S(4), valL + S(40), y + rowH - S(6) };
			widgets_.push_back(t);
		} else {
			widgets_.push_back(w);
		}
		y += rowH;
	}
	if (!status_.empty()) {
		Widget st;
		st.type = WType::Label;
		st.rc = { x0, H - pad - statusH, x1, H - pad };
		st.text = status_;
		st.id = -1;
		widgets_.push_back(st);
	}
	if (needFit_) fitView();
	clampView();
}

// ---------------------------------------------------------------------------
// 表示の範囲
Rect Editor::imageRect() const {
	if (hasImageBounds_ && conR_ > conL_ && conB_ > conT_) return { conL_, conT_, conR_, conB_ };
	return { -320, -180, 320, 180 };  // 画像がないとき (読み込み中) の仮の範囲
}

Rect Editor::rawContent() const {
	if (frozen_) return *frozen_;
	Rect r = imageRect();
	auto add = [&](double x, double y) {
		r.l = std::min(r.l, x);
		r.t = std::min(r.t, y);
		r.r = std::max(r.r, x);
		r.b = std::max(r.b, y);
	};
	for (auto& reg : doc_.regions)
		for (auto& p : reg.points) add(p.x, p.y);
	if (drawer_)
		for (auto& p : drawer_->points()) add(p.x, p.y);
	return r;
}

double Editor::fitZoom() const {
	const Rect img = imageRect();
	return std::max(1e-6, std::min(canvasW() / std::max(1.0, img.r - img.l), canvasH() / std::max(1.0, img.b - img.t)));
}

void Editor::fitView() {
	const Rect img = imageRect();
	zoom_ = fitZoom();
	viewX_ = (img.l + img.r) / 2;
	viewY_ = (img.t + img.b) / 2;
	if (!images_.empty()) needFit_ = false;
}

// はみ出す向きだけ、表示範囲の半分の余白まで動かせる (画像の端をキャンバスの真ん中まで)。はみ出していない向きは真ん中に置く
void Editor::clampView() {
	const Rect c = rawContent();
	const double visW = canvasW() / zoom_, visH = canvasH() / zoom_;
	if (c.r - c.l > visW) {
		viewX_ = std::clamp(viewX_, c.l, c.r);
	} else {
		viewX_ = (c.l + c.r) / 2;
	}
	if (c.b - c.t > visH) {
		viewY_ = std::clamp(viewY_, c.t, c.b);
	} else {
		viewY_ = (c.t + c.b) / 2;
	}
}

G::PointF Editor::toScreen(double x, double y) const {
	const double cx = (rcCanvas_.left + rcCanvas_.right) * 0.5, cy = (rcCanvas_.top + rcCanvas_.bottom) * 0.5;
	return G::PointF((G::REAL)(cx + (x - viewX_) * zoom_), (G::REAL)(cy + (y - viewY_) * zoom_));
}

void Editor::toImage(int sx, int sy, double& x, double& y) const {
	const double cx = (rcCanvas_.left + rcCanvas_.right) * 0.5, cy = (rcCanvas_.top + rcCanvas_.bottom) * 0.5;
	x = (sx - cx) / zoom_ + viewX_;
	y = (sy - cy) / zoom_ + viewY_;
}

bool Editor::scrollVisible(bool horizontal) const {
	const Rect c = rawContent();
	return horizontal ? (c.r - c.l) * zoom_ > canvasW() + 0.5 : (c.b - c.t) * zoom_ > canvasH() + 0.5;
}

void Editor::scrollGeometry(bool horizontal, RECT& track, RECT& thumb, double& lo, double& hi) const {
	const int t = (int)std::lround(10 * s_);
	const Rect c = rawContent();
	if (horizontal) {
		track = { rcCanvas_.left, rcCanvas_.bottom - t, rcCanvas_.right - (scrollVisible(false) ? t : 0), rcCanvas_.bottom };
		const double vis = canvasW() / zoom_;
		lo = c.l - vis / 2;
		hi = c.r + vis / 2;
		const double len = track.right - track.left;
		thumb = track;
		thumb.left = track.left + (LONG)((viewX_ - vis / 2 - lo) / (hi - lo) * len);
		thumb.right = track.left + (LONG)((viewX_ + vis / 2 - lo) / (hi - lo) * len);
	} else {
		track = { rcCanvas_.right - t, rcCanvas_.top, rcCanvas_.right, rcCanvas_.bottom - (scrollVisible(true) ? t : 0) };
		const double vis = canvasH() / zoom_;
		lo = c.t - vis / 2;
		hi = c.b + vis / 2;
		const double len = track.bottom - track.top;
		thumb = track;
		thumb.top = track.top + (LONG)((viewY_ - vis / 2 - lo) / (hi - lo) * len);
		thumb.bottom = track.top + (LONG)((viewY_ + vis / 2 - lo) / (hi - lo) * len);
	}
}

// ---------------------------------------------------------------------------
// 描画
void Editor::paint(HDC hdc) {
	const int W = rcClient_.right, H = rcClient_.bottom;
	if (W <= 0 || H <= 0) return;
	if (!memDC_ || memW_ != W || memH_ != H) {
		if (memDC_) {
			SelectObject(memDC_, memOld_);
			DeleteObject(memBmp_);
			DeleteDC(memDC_);
		}
		memDC_ = CreateCompatibleDC(hdc);
		memBmp_ = CreateCompatibleBitmap(hdc, W, H);
		memOld_ = SelectObject(memDC_, memBmp_);
		memW_ = W;
		memH_ = H;
	}
	{
		G::Graphics g(memDC_);
		g.SetSmoothingMode(G::SmoothingModeAntiAlias);
		g.SetTextRenderingHint(G::TextRenderingHintClearTypeGridFit);
		g.Clear(kBg);
		g.SetClip(toRectF(rcCanvas_));
		paintCanvas(g);
		g.ResetClip();
		paintPanel(g);
	}
	BitBlt(hdc, 0, 0, W, H, memDC_, 0, 0, SRCCOPY);
}

// 消える部分 (領域の座標)：内側を消すなら有効な領域の和、領域反転なら画像の範囲からその和を引いたもの。ぼかしは表さない
G::Region* Editor::eraseRegion() {
	std::vector<uint8_t> key = serialize(doc_);
	const Rect img = imageRect();
	const double extra[5] = { invert_ ? 1.0 : 0.0, img.l, img.t, img.r, img.b };
	key.insert(key.end(), (const uint8_t*)extra, (const uint8_t*)extra + sizeof(extra));
	if (key == eraseKey_) return eraseRegion_.get();
	eraseKey_ = std::move(key);
	eraseRegion_.reset();
	std::unique_ptr<G::Region> uni;
	for (auto& r : doc_.regions) {
		if (!r.enabled || isDegenerate(r.toRing())) continue;
		std::vector<G::PointF> pts;
		for (auto& p : r.points) pts.push_back(G::PointF(p.x, p.y));
		G::GraphicsPath path(G::FillModeWinding);
		path.AddPolygon(pts.data(), (INT)pts.size());
		if (!uni) {
			uni = std::make_unique<G::Region>(&path);
		} else {
			uni->Union(&path);
		}
	}
	if (!uni) return nullptr;
	if (invert_) {
		auto all = std::make_unique<G::Region>(G::RectF((G::REAL)img.l, (G::REAL)img.t, (G::REAL)(img.r - img.l), (G::REAL)(img.b - img.t)));
		all->Exclude(uni.get());
		eraseRegion_ = std::move(all);
	} else {
		eraseRegion_ = std::move(uni);
	}
	return eraseRegion_.get();
}

void Editor::paintPoint(G::Graphics& g, G::PointF c, bool hover, bool selected, float extra) {
	const float S = (float)s_;
	const float r = (float)((hover ? kPointRadius + kHoverBonus : kPointRadius) * S) + extra * S;
	if (selected) {
		const float q = r + (float)(kRingGap * S) + S;
		G::Pen ring(kRed, 2 * S);
		g.DrawEllipse(&ring, c.X - q, c.Y - q, 2 * q, 2 * q);
	}
	G::Pen halo(G::Color(128, 0, 0, 0), 3.5f * S);
	g.DrawEllipse(&halo, c.X - r, c.Y - r, 2 * r, 2 * r);
	G::SolidBrush fill(kRed);
	G::Pen white(G::Color(255, 255, 255, 255), 1.5f * S);
	g.FillEllipse(&fill, c.X - r, c.Y - r, 2 * r, 2 * r);
	g.DrawEllipse(&white, c.X - r, c.Y - r, 2 * r, 2 * r);
}

void Editor::paintRegion(G::Graphics& g, int ri, bool selected) {
	const AreaRegion& reg = doc_.regions[ri];
	if (reg.points.empty()) return;
	const float S = (float)s_;
	// 無効の領域は半透明。選んだ領域があるときは、ほかの領域の線を薄く
	const bool active = selected || selRegion_ < 0 || drawer_;
	const int lineAlpha = (reg.enabled ? 255 : kDisabledAlpha) * (active ? 2 : 1) / 2;
	const bool hovered = hover_.kind == HitKind::Line && hover_.region == ri;
	std::vector<G::PointF> pts;
	for (auto& p : reg.points) pts.push_back(toScreen(p.x, p.y));
	if (pts.size() >= 2) {
		const float t = (hovered ? 3.0f : 2.0f) * S;
		G::Pen white(G::Color(lineAlpha, 255, 255, 255), t + 2 * S);
		white.SetLineJoin(G::LineJoinRound);
		G::Pen red(G::Color(lineAlpha, kRed.GetR(), kRed.GetG(), kRed.GetB()), t);
		red.SetLineJoin(G::LineJoinRound);
		g.DrawPolygon(&white, pts.data(), (INT)pts.size());
		g.DrawPolygon(&red, pts.data(), (INT)pts.size());
	}
	// 点 (無効の領域は、点を描いた後に重ねて薄くする代わりに、点を描かない透明度で)
	for (int i = 0; i < (int)pts.size(); i++) {
		const bool hov = hover_.kind == HitKind::Point && hover_.region == ri && hover_.point == i;
		const bool isSel = selected && selPoint_ == i;
		const bool dragging = drag_ == Drag::Point && selRegion_ == ri && selPoint_ == i;
		if (!reg.enabled) {
			// 無効：半透明の点
			const float r = (float)(kPointRadius * S);
			G::SolidBrush fill(G::Color(kDisabledAlpha, kRed.GetR(), kRed.GetG(), kRed.GetB()));
			G::Pen white(G::Color(kDisabledAlpha, 255, 255, 255), 1.5f * S);
			g.FillEllipse(&fill, pts[i].X - r, pts[i].Y - r, 2 * r, 2 * r);
			g.DrawEllipse(&white, pts[i].X - r, pts[i].Y - r, 2 * r, 2 * r);
			if (isSel) {
				const float q = r + (float)(kRingGap * S) + S;
				G::Pen ring(G::Color(kDisabledAlpha, kRed.GetR(), kRed.GetG(), kRed.GetB()), 2 * S);
				g.DrawEllipse(&ring, pts[i].X - q, pts[i].Y - q, 2 * q, 2 * q);
			}
			continue;
		}
		paintPoint(g, pts[i], hov || dragging, isSel);
	}
}

void Editor::paintDrawing(G::Graphics& g) {
	if (!drawer_ || drawer_->points().empty()) return;
	const float S = (float)s_;
	const Ring& pts = drawer_->points();
	std::vector<G::PointF> sp;
	for (auto& p : pts) sp.push_back(toScreen(p.x, p.y));
	G::Pen white(G::Color(255, 255, 255, 255), 4 * S);
	white.SetLineJoin(G::LineJoinRound);
	G::Pen red(kRed, 2 * S);
	red.SetLineJoin(G::LineJoinRound);
	if (sp.size() >= 2) {
		g.DrawLines(&white, sp.data(), (INT)sp.size());
		g.DrawLines(&red, sp.data(), (INT)sp.size());
	}
	bool overFirst = false;
	if (drawCursorOn_) {
		const G::PointF cur = toScreen(drawCursorX_, drawCursorY_);
		overFirst = (int)pts.size() >= kMinPoints && std::hypot(cur.X - sp[0].X, cur.Y - sp[0].Y) <= kPointHitRadiusScreen * s_;
		const G::PointF target = overFirst ? sp[0] : cur;
		G::Pen faint(G::Color(153, kRed.GetR(), kRed.GetG(), kRed.GetB()), 2 * S);
		g.DrawLine(&faint, sp.back(), target);
		if (!overFirst && sp.size() >= 2) {
			G::Pen dash(G::Color(153, kRed.GetR(), kRed.GetG(), kRed.GetB()), 1 * S);
			dash.SetDashStyle(G::DashStyleDash);
			g.DrawLine(&dash, target, sp[0]);
		}
	}
	for (int i = 0; i < (int)sp.size(); i++) paintPoint(g, sp[i], false, false, i == 0 && overFirst ? 3.0f : 0.0f);
}

void Editor::paintHint(G::Graphics& g, const wchar_t* text) {
	G::Font font(family_.get(), (G::REAL)(12 * s_), G::FontStyleRegular, G::UnitPixel);
	G::RectF box;
	const G::RectF lay((G::REAL)(rcCanvas_.left + 10 * s_), (G::REAL)(rcCanvas_.top + 7 * s_), (G::REAL)std::max(10.0, canvasW() - 150 * s_), 200);
	g.MeasureString(text, -1, &font, lay, &box);
	G::RectF bg(box.X - (G::REAL)(6 * s_), box.Y - (G::REAL)(3 * s_), box.Width + (G::REAL)(12 * s_), box.Height + (G::REAL)(6 * s_));
	G::SolidBrush back(G::Color(150, 0, 0, 0));
	g.FillRectangle(&back, bg);
	G::SolidBrush tb(G::Color(255, 255, 255, 255));
	g.DrawString(text, -1, &font, lay, nullptr, &tb);
}

void Editor::paintCanvas(G::Graphics& g) {
	const float S = (float)s_;
	// 背景のチェック柄
	{
		const int cs = (int)std::lround(12 * s_);
		G::SolidBrush b1(kChk1), b2(kChk2);
		g.FillRectangle(&b2, toRectF(rcCanvas_));
		for (int y = rcCanvas_.top, j = 0; y < rcCanvas_.bottom; y += cs, j++) {
			for (int x = rcCanvas_.left, i = 0; x < rcCanvas_.right; x += cs, i++) {
				if ((i + j) & 1) g.FillRectangle(&b1, x, y, cs, cs);
			}
		}
	}
	const double scx = (rcCanvas_.left + rcCanvas_.right) * 0.5, scy = (rcCanvas_.top + rcCanvas_.bottom) * 0.5;
	// 画像 (このエフェクトの前)
	const Rect img = imageRect();
	if (!images_.empty()) {
		g.SetInterpolationMode(drag_ == Drag::None ? G::InterpolationModeHighQualityBilinear : G::InterpolationModeBilinear);
		g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
		for (auto& vi : images_) {
			// 画面 = 表示の変換 × オブジェクトの位置・回転・拡大率 × 画像
			G::Matrix m;
			m.Translate((G::REAL)(scx - viewX_ * zoom_), (G::REAL)(scy - viewY_ * zoom_));
			m.Scale((G::REAL)zoom_, (G::REAL)zoom_);
			m.Translate((G::REAL)vi.xf.x, (G::REAL)vi.xf.y);
			m.Rotate((G::REAL)vi.xf.rz);
			m.Scale((G::REAL)vi.xf.sx, (G::REAL)vi.xf.sy);
			m.Translate((G::REAL)-vi.xf.cx, (G::REAL)-vi.xf.cy);
			g.SetTransform(&m);
			g.DrawImage(vi.bmp.get(), G::RectF((G::REAL)(-vi.w / 2.0), (G::REAL)(-vi.h / 2.0), (G::REAL)vi.w, (G::REAL)vi.h), 0, 0, (G::REAL)vi.w,
						(G::REAL)vi.h, G::UnitPixel);
		}
		g.ResetTransform();
		g.SetPixelOffsetMode(G::PixelOffsetModeDefault);
	} else {
		const G::PointF tl = toScreen(img.l, img.t);
		G::Pen pen(kBorder, 1);
		pen.SetDashStyle(G::DashStyleDash);
		g.DrawRectangle(&pen, G::RectF(tl.X, tl.Y, (G::REAL)((img.r - img.l) * zoom_), (G::REAL)((img.b - img.t) * zoom_)));
	}

	G::Font font(family_.get(), (G::REAL)(12.5 * s_), G::FontStyleRegular, G::UnitPixel);
	G::StringFormat center;
	center.SetAlignment(G::StringAlignmentCenter);
	center.SetLineAlignment(G::StringAlignmentCenter);
	if (!found_ || !loaded_) {
		G::SolidBrush tb(kText);
		g.DrawString(found_ ? L"読み込み中…" : status_.c_str(), -1, &font, toRectF(rcCanvas_), &center, &tb);
	} else if (images_.empty()) {
		G::SolidBrush tb(kTextDim);
		RECT r = rcCanvas_;
		r.top = r.bottom - (LONG)(28 * s_);
		g.DrawString(L"画像を取得しています…（プレビューを更新すると表示されます）", -1, &font, toRectF(r), &center, &tb);
	}

	if (found_ && loaded_) {
		// 消える部分 (赤の半透明)
		if (G::Region* er = eraseRegion()) {
			G::Matrix m;
			m.Translate((G::REAL)(scx - viewX_ * zoom_), (G::REAL)(scy - viewY_ * zoom_));
			m.Scale((G::REAL)zoom_, (G::REAL)zoom_);
			g.SetTransform(&m);
			G::SolidBrush eb(kErase);
			g.FillRegion(&eb, er);
			g.ResetTransform();
		}
		// 領域 (選んだ領域を最後に＝上に)
		const int sel = drawer_ ? -1 : selRegion_;
		for (int r = 0; r < (int)doc_.regions.size(); r++)
			if (r != sel) paintRegion(g, r, false);
		if (sel >= 0 && sel < (int)doc_.regions.size()) paintRegion(g, sel, true);
		// 線にカーソルを合わせたとき、点が増える位置
		if (hover_.kind == HitKind::Line && !drawer_ && drag_ == Drag::None && hover_.region >= 0 && hover_.region < (int)doc_.regions.size() &&
			canInsertPoint((int)doc_.regions[hover_.region].points.size())) {
			const G::PointF c = toScreen(hover_.line.point.x, hover_.line.point.y);
			const float r = (float)(kPointRadius * S);
			G::SolidBrush gb(kGhost);
			g.FillEllipse(&gb, c.X - r, c.Y - r, 2 * r, 2 * r);
		}
		paintDrawing(g);
		if (drawer_) paintHint(g, L"クリックで点を置きます。最初の点のクリックかダブルクリックで閉じます（右クリック・Esc でやめる）");
		if (group_ && !drawer_) {
			G::SolidBrush tb(kTextDim);
			RECT r = rcCanvas_;
			r.left += (LONG)(8 * s_);
			r.top = r.bottom - (LONG)(26 * s_);
			G::StringFormat left;
			left.SetAlignment(G::StringAlignmentNear);
			left.SetLineAlignment(G::StringAlignmentCenter);
			g.DrawString(L"グループ制御：配下のオブジェクトを重ねて表示しています（座標はグループ制御の位置が原点）", -1, &font, toRectF(r), &left, &tb);
		}
	}

	// 右上のボタン (＋・－・表示を初期化・画像を読み直す)
	for (int i = 0; i < 4; i++) {
		const RECT& r = i == 0 ? rcAdd_ : i == 1 ? rcDel_ : i == 2 ? rcFit_ : rcRefresh_;
		bool enabled = true;
		bool on = false;
		if (i == 0) {
			enabled = found_ && loaded_ && (drawer_ || canAddRegion((int)doc_.regions.size()));
			on = drawer_.has_value();
		} else if (i == 1) {
			enabled = found_ && loaded_ && hasSel() && !drawer_;
		}
		fillRound(g, r, 3 * S, on ? kButtonOn : enabled ? G::Color(230, 70, 70, 70) : G::Color(230, 52, 52, 52));
		G::Pen pen(enabled ? kText : kTextDim, 1.4f * S);
		const float cx = (r.left + r.right) / 2.0f, cy = (r.top + r.bottom) / 2.0f, a = 7 * S;
		if (i == 0) {
			g.DrawLine(&pen, cx - a, cy, cx + a, cy);
			g.DrawLine(&pen, cx, cy - a, cx, cy + a);
		} else if (i == 1) {
			g.DrawLine(&pen, cx - a, cy, cx + a, cy);
		} else if (i == 2) {
			// 十字の矢印
			g.DrawLine(&pen, cx - a, cy, cx + a, cy);
			g.DrawLine(&pen, cx, cy - a, cx, cy + a);
			const float h = 2.5f * S;
			G::PointF arrows[4][3] = { { G::PointF(cx - a, cy), G::PointF(cx - a + h, cy - h), G::PointF(cx - a + h, cy + h) },
									   { G::PointF(cx + a, cy), G::PointF(cx + a - h, cy - h), G::PointF(cx + a - h, cy + h) },
									   { G::PointF(cx, cy - a), G::PointF(cx - h, cy - a + h), G::PointF(cx + h, cy - a + h) },
									   { G::PointF(cx, cy + a), G::PointF(cx - h, cy + a - h), G::PointF(cx + h, cy + a - h) } };
			G::SolidBrush br(kText);
			for (auto& t : arrows) g.FillPolygon(&br, t, 3);
		} else {
			// 円形の矢印
			const float rr = 6 * S;
			g.DrawArc(&pen, cx - rr, cy - rr, 2 * rr, 2 * rr, 300, 280);
			const float ex = cx + rr * std::cos(300 * 3.14159265f / 180), ey = cy + rr * std::sin(300 * 3.14159265f / 180);
			const float h = 3 * S;
			G::PointF tri[3] = { G::PointF(ex + h, ey - h * 0.2f), G::PointF(ex - h * 0.6f, ey - h), G::PointF(ex - h * 0.2f, ey + h) };
			G::SolidBrush br(kText);
			g.FillPolygon(&br, tri, 3);
		}
	}

	// スクロールバー (拡大して画像がはみ出している時だけ)
	for (int i = 0; i < 2; i++) {
		const bool horiz = i == 0;
		if (!scrollVisible(horiz)) continue;
		RECT track, thumb;
		double lo, hi;
		scrollGeometry(horiz, track, thumb, lo, hi);
		G::SolidBrush tb(G::Color(120, 20, 20, 20));
		g.FillRectangle(&tb, toRectF(track));
		fillRound(g, thumb, 3 * S, kScroll);
	}
}

void Editor::paintPanel(G::Graphics& g) {
	const float S = (float)s_;
	G::SolidBrush pb(kPanel);
	g.FillRectangle(&pb, toRectF(rcPanel_));
	G::Pen line(kBorder, 1);
	g.DrawLine(&line, (G::REAL)rcPanel_.left, (G::REAL)rcPanel_.top + 0.5f, (G::REAL)rcPanel_.right, (G::REAL)rcPanel_.top + 0.5f);

	G::Font font(family_.get(), (G::REAL)(12.5 * s_), G::FontStyleRegular, G::UnitPixel);
	G::Font small(family_.get(), (G::REAL)(11.5 * s_), G::FontStyleRegular, G::UnitPixel);
	G::StringFormat center, left;
	center.SetAlignment(G::StringAlignmentCenter);
	center.SetLineAlignment(G::StringAlignmentCenter);
	left.SetAlignment(G::StringAlignmentNear);
	left.SetLineAlignment(G::StringAlignmentCenter);
	G::SolidBrush text(kText), dim(kTextDim);

	for (size_t i = 0; i < widgets_.size(); i++) {
		const Widget& w = widgets_[i];
		switch (w.type) {
			case WType::Label: g.DrawString(w.text.c_str(), -1, w.id == -1 ? &small : &font, toRectF(w.rc), &left, w.id == -1 ? &dim : &text); break;
			case WType::Header: g.DrawString(w.text.c_str(), -1, &font, toRectF(w.rc), &left, &dim); break;
			case WType::Toggle: {
				const bool on = getField(w.field) != 0;
				const RECT& r = w.rc;
				const float hgt = (float)(r.bottom - r.top);
				fillRound(g, r, hgt / 2, on ? kToggleOn : kToggleOff);
				const float knob = hgt - 4 * S;
				const float kx = on ? r.right - 2 * S - knob : r.left + 2 * S;
				G::SolidBrush kb(G::Color(255, 40, 40, 40));
				g.FillEllipse(&kb, kx, r.top + 2 * S, knob, knob);
				break;
			}
			case WType::Number: {
				fillRound(g, w.rc, 2 * S, kBar);
				G::SolidBrush side(kBarSide);
				g.FillRectangle(&side, toRectF(w.rcMinus));
				g.FillRectangle(&side, toRectF(w.rcPlus));
				g.DrawString(L"−", -1, &font, toRectF(w.rcMinus), &center, &dim);
				g.DrawString(L"+", -1, &font, toRectF(w.rcPlus), &center, &dim);
				if (i != editingWidget_) g.DrawString(formatValue(w.field, getField(w.field)).c_str(), -1, &font, toRectF(w.rcValue), &center, &text);
				break;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// 当たり判定 (点 ＞ 線。選んだ領域 → 後から作った領域の順)
Editor::Hit Editor::hitTest(int sx, int sy) const {
	Hit none;
	if (drawer_ || !found_ || !loaded_) return none;
	double ix, iy;
	toImage(sx, sy, ix, iy);
	const Pt lp{ ix, iy };
	std::vector<int> order;
	if (selRegion_ >= 0 && selRegion_ < (int)doc_.regions.size()) order.push_back(selRegion_);
	for (int i = (int)doc_.regions.size() - 1; i >= 0; i--)
		if (i != selRegion_) order.push_back(i);
	const double ptTol = kPointHitRadiusScreen * s_ / zoom_, lineTol = kLineHitToleranceScreen * s_ / zoom_;
	for (int r : order) {
		const int i = hitPoint(doc_.regions[r].toRing(), lp, ptTol);
		if (i >= 0) {
			Hit h;
			h.kind = HitKind::Point;
			h.region = r;
			h.point = i;
			return h;
		}
	}
	for (int r : order) {
		if (doc_.regions[r].points.size() < 2) continue;
		if (auto lh = hitLine(doc_.regions[r].toRing(), lp, lineTol)) {
			Hit h;
			h.kind = HitKind::Line;
			h.region = r;
			h.line = *lh;
			return h;
		}
	}
	return none;
}

bool Editor::sameHover(const Hit& a, const Hit& b) const {
	if (a.kind != b.kind || a.region != b.region || a.point != b.point) return false;
	if (a.kind == HitKind::Line) return std::hypot(a.line.point.x - b.line.point.x, a.line.point.y - b.line.point.y) < 1e-3;
	return true;
}

// ---------------------------------------------------------------------------
// マウス操作
void Editor::onLButtonDown(int x, int y, bool dbl) {
	if (edit_ && IsWindowVisible(edit_)) endTextEdit(true);
	SetFocus(hwnd_);
	if (inRect(rcCanvas_, x, y)) {
		if (inRect(rcAdd_, x, y)) {
			toggleDrawing();
			return;
		}
		if (inRect(rcDel_, x, y)) {
			minusButton();
			return;
		}
		if (inRect(rcFit_, x, y)) {
			fitView();
			clampView();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return;
		}
		if (inRect(rcRefresh_, x, y)) {
			requestImage();
			return;
		}
		for (int i = 0; i < 2; i++) {
			const bool horiz = i == 0;
			if (!scrollVisible(horiz)) continue;
			RECT track, thumb;
			double lo, hi;
			scrollGeometry(horiz, track, thumb, lo, hi);
			if (inRect(track, x, y)) {
				drag_ = horiz ? Drag::HScroll : Drag::VScroll;
				dragStartX_ = x;
				dragStartY_ = y;
				dragViewX_ = viewX_;
				dragViewY_ = viewY_;
				frozen_ = rawContent();
				SetCapture(hwnd_);
				return;
			}
		}
		if (!found_ || !loaded_) return;
		double ix, iy;
		toImage(x, y, ix, iy);
		if (drawer_) {
			RegionDrawer::Result r;
			if (dbl) {
				r = drawer_->doubleClick();
			} else {
				r = drawer_->click({ ix, iy }, kPointHitRadiusScreen * s_ / zoom_);
			}
			if (r == RegionDrawer::Result::Closed) {
				finishDrawing();
			} else {
				layout();
				InvalidateRect(hwnd_, nullptr, FALSE);
			}
			return;
		}
		const Hit hit = hitTest(x, y);
		hover_ = Hit{};
		if (hit.kind == HitKind::Point) {
			selRegion_ = hit.region;
			selPoint_ = hit.point;
			dragInserted_ = false;
		} else if (hit.kind == HitKind::Line) {
			auto& pts = doc_.regions[hit.region].points;
			if (!canInsertPoint((int)pts.size())) {
				MessageBeep(MB_OK);
				return;
			}
			// 点を足して、そのままドラッグできるようにする (足してから離すまでが「元に戻す」の1回分)
			const Pt q = round01(hit.line.point);
			const int at = hit.line.insertIndex();
			pts.insert(pts.begin() + at, AreaPoint{ (float)q.x, (float)q.y });
			selRegion_ = hit.region;
			selPoint_ = at;
			dragInserted_ = true;
		} else {
			selRegion_ = selPoint_ = -1;
			layout();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return;
		}
		drag_ = Drag::Point;
		dragStartX_ = x;
		dragStartY_ = y;
		dragMoved_ = false;
		dragOffX_ = doc_.regions[selRegion_].points[selPoint_].x - ix;
		dragOffY_ = doc_.regions[selRegion_].points[selPoint_].y - iy;
		SetCapture(hwnd_);
		layout();
		InvalidateRect(hwnd_, nullptr, FALSE);
		return;
	}
	// 下の値の欄
	for (size_t i = 0; i < widgets_.size(); i++) {
		Widget& w = widgets_[i];
		if (!inRect(w.rc, x, y)) continue;
		if (w.type == WType::Toggle) {
			setField(w.field, getField(w.field) != 0 ? 0 : 1);
			commit();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return;
		}
		if (w.type == WType::Number) {
			const FieldMeta& m = kFields[w.field];
			if (inRect(w.rcMinus, x, y) || inRect(w.rcPlus, x, y)) {
				const double d = inRect(w.rcMinus, x, y) ? -m.step : m.step;
				setField(w.field, getField(w.field) + d);
				commit();
				InvalidateRect(hwnd_, nullptr, FALSE);
				return;
			}
			drag_ = Drag::Number;
			dragWidget_ = i;
			dragStartX_ = x;
			dragStartY_ = y;
			dragStartValue_ = getField(w.field);
			dragMoved_ = false;
			SetCapture(hwnd_);
			return;
		}
	}
}

void Editor::onMouseMove(int x, int y, WPARAM keys) {
	if (drag_ == Drag::None) {
		if (drawer_) {
			const bool in = inRect(rcCanvas_, x, y);
			double ix = 0, iy = 0;
			toImage(x, y, ix, iy);
			if (in != drawCursorOn_ || (in && (ix != drawCursorX_ || iy != drawCursorY_))) {
				drawCursorOn_ = in;
				drawCursorX_ = ix;
				drawCursorY_ = iy;
				InvalidateRect(hwnd_, nullptr, FALSE);
			}
			return;
		}
		Hit h;
		if (inRect(rcCanvas_, x, y) && !inRect(rcAdd_, x, y) && !inRect(rcDel_, x, y) && !inRect(rcFit_, x, y) && !inRect(rcRefresh_, x, y)) h = hitTest(x, y);
		if (!sameHover(h, hover_)) {
			hover_ = h;
			InvalidateRect(hwnd_, nullptr, FALSE);
		}
		return;
	}
	if (std::abs(x - dragStartX_) > 2 || std::abs(y - dragStartY_) > 2) {
		if (!dragMoved_ && drag_ == Drag::Point) frozen_ = rawContent();  // ドラッグ中は表示の範囲を変えない
		dragMoved_ = true;
	}
	double ix, iy;
	toImage(x, y, ix, iy);
	switch (drag_) {
		case Drag::Point:
			if (dragMoved_ && hasSel()) {
				auto& p = doc_.regions[selRegion_].points[selPoint_];
				p.x = (float)round01(ix + dragOffX_);
				p.y = (float)round01(iy + dragOffY_);
				layout();
			}
			break;
		case Drag::Pan:
			viewX_ = dragViewX_ - (x - dragStartX_) / zoom_;
			viewY_ = dragViewY_ - (y - dragStartY_) / zoom_;
			clampView();
			break;
		case Drag::HScroll:
		case Drag::VScroll: {
			RECT track, thumb;
			double lo, hi;
			const bool horiz = drag_ == Drag::HScroll;
			scrollGeometry(horiz, track, thumb, lo, hi);
			const double len = horiz ? track.right - track.left : track.bottom - track.top;
			if (horiz) {
				viewX_ = dragViewX_ + (x - dragStartX_) * (hi - lo) / std::max(1.0, len);
			} else {
				viewY_ = dragViewY_ + (y - dragStartY_) * (hi - lo) / std::max(1.0, len);
			}
			clampView();
			break;
		}
		case Drag::Number:
			if (dragWidget_ < widgets_.size() && dragMoved_) {
				const Widget& w = widgets_[dragWidget_];
				double rate = kFields[w.field].dragRate;
				if (keys & MK_SHIFT) rate *= 0.1;
				if (keys & MK_CONTROL) rate *= 10;
				setField(w.field, dragStartValue_ + (x - dragStartX_) * rate);
			}
			break;
		default: break;
	}
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::endPointDrag() {
	const bool save = dragMoved_ || dragInserted_;
	dragInserted_ = false;
	frozen_.reset();
	if (save) commit();
	clampView();
	layout();
}

void Editor::onLButtonUp() {
	const Drag d = drag_;
	drag_ = Drag::None;
	ReleaseCapture();
	if (d == Drag::Point) endPointDrag();
	if (d == Drag::HScroll || d == Drag::VScroll) frozen_.reset();
	if (d == Drag::Number) {
		if (dragMoved_) {
			commit();
		} else if (dragWidget_ < widgets_.size()) {
			beginTextEdit(dragWidget_);
		}
	}
	if (pendingReload_) {
		pendingReload_ = false;
		reload();
	}
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::onRButtonDown(int x, int y) {
	if (drag_ != Drag::None || !inRect(rcCanvas_, x, y) || !found_ || !loaded_) return;
	if (drawer_) {
		cancelDrawing();
		return;
	}
	const Hit hit = hitTest(x, y);
	if (hit.kind == HitKind::Point) rightClickPoint(hit.region, hit.point);
}

void Editor::beginTextEdit(size_t wi) {
	if (wi >= widgets_.size() || !edit_) return;
	const Widget& w = widgets_[wi];
	editingWidget_ = wi;
	wchar_t buf[64];
	std::swprintf(buf, 64, L"%.*f", kFields[w.field].decimals, getField(w.field));
	SetWindowTextW(edit_, buf);
	const RECT& r = w.rcValue;
	const int eh = (int)(20 * s_);
	MoveWindow(edit_, r.left + 2, (r.top + r.bottom - eh) / 2, r.right - r.left - 4, eh, TRUE);
	ShowWindow(edit_, SW_SHOW);
	SetFocus(edit_);
	SendMessageW(edit_, EM_SETSEL, 0, -1);
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::endTextEdit(bool apply) {
	if (editingWidget_ == (size_t)-1) return;
	const size_t wi = editingWidget_;
	editingWidget_ = (size_t)-1;
	if (apply && wi < widgets_.size()) {
		wchar_t buf[64] = {};
		GetWindowTextW(edit_, buf, 64);
		// 全角の数字・記号も受け付ける
		for (wchar_t& c : buf) {
			if (c >= L'０' && c <= L'９') c = (wchar_t)(L'0' + (c - L'０'));
			if (c == L'．') c = L'.';
			if (c == L'－' || c == L'ー' || c == L'−') c = L'-';
		}
		wchar_t* end = nullptr;
		const double v = std::wcstod(buf, &end);
		if (end != buf) {
			setField(widgets_[wi].field, v);
			commit();
		}
	}
	ShowWindow(edit_, SW_HIDE);
	if (GetFocus() == edit_) SetFocus(hwnd_);
	if (pendingReload_) {
		pendingReload_ = false;
		reload();
	}
	InvalidateRect(hwnd_, nullptr, FALSE);
}

void Editor::zoomAt(int sx, int sy, double factor) {
	double ix, iy;
	toImage(sx, sy, ix, iy);
	const double fit = fitZoom();
	zoom_ = std::clamp(zoom_ * factor, fit * kZoomMinRel, fit * kZoomMaxRel);
	double nx, ny;
	toImage(sx, sy, nx, ny);
	viewX_ += ix - nx;
	viewY_ += iy - ny;
	clampView();
	InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------------------
LRESULT CALLBACK Editor::editProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	auto* self = (Editor*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
	if (self) {
		if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
			self->endTextEdit(wp == VK_RETURN);
			return 0;
		}
		if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
		if (msg == WM_KILLFOCUS) {
			LRESULT r = CallWindowProcW(self->editOrigProc_, hwnd, msg, wp, lp);
			self->endTextEdit(true);
			return r;
		}
		return CallWindowProcW(self->editOrigProc_, hwnd, msg, wp, lp);
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK Editor::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	Editor* self = nullptr;
	if (msg == WM_NCCREATE) {
		self = (Editor*)((CREATESTRUCTW*)lp)->lpCreateParams;
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
		self->hwnd_ = hwnd;
	} else {
		self = (Editor*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
	}
	if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
	return self->handle(msg, wp, lp);
}

LRESULT Editor::handle(UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
		case WM_SIZE:
			layout();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return 0;
		case WM_DPICHANGED: {
			s_ = HIWORD(wp) / 96.0;
			const RECT* r = (const RECT*)lp;
			SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
			return 0;
		}
		case WM_GETMINMAXINFO: {
			auto* mm = (MINMAXINFO*)lp;
			mm->ptMinTrackSize.x = (LONG)(380 * s_);
			mm->ptMinTrackSize.y = (LONG)(380 * s_);
			return 0;
		}
		case WM_ERASEBKGND: return 1;
		case WM_PAINT: {
			PAINTSTRUCT ps;
			HDC hdc = BeginPaint(hwnd_, &ps);
			paint(hdc);
			EndPaint(hwnd_, &ps);
			return 0;
		}
		case WM_CTLCOLOREDIT: {
			static HBRUSH br = CreateSolidBrush(RGB(74, 74, 74));
			SetTextColor((HDC)wp, RGB(240, 240, 240));
			SetBkColor((HDC)wp, RGB(74, 74, 74));
			return (LRESULT)br;
		}
		case WM_LBUTTONDOWN: onLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), false); return 0;
		case WM_LBUTTONDBLCLK: onLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), drawer_.has_value()); return 0;
		case WM_MOUSEMOVE: onMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), wp); return 0;
		case WM_MOUSELEAVE: break;
		case WM_LBUTTONUP:
			if (drag_ != Drag::None && drag_ != Drag::Pan) onLButtonUp();
			return 0;
		case WM_MBUTTONDOWN: {
			const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			if (inRect(rcCanvas_, x, y) && drag_ == Drag::None) {
				drag_ = Drag::Pan;
				dragStartX_ = x;
				dragStartY_ = y;
				dragViewX_ = viewX_;
				dragViewY_ = viewY_;
				hover_ = Hit{};
				SetCapture(hwnd_);
			}
			return 0;
		}
		case WM_MBUTTONUP:
			if (drag_ == Drag::Pan) {
				drag_ = Drag::None;
				ReleaseCapture();
				if (pendingReload_) {
					pendingReload_ = false;
					reload();
				}
				InvalidateRect(hwnd_, nullptr, FALSE);
			}
			return 0;
		case WM_RBUTTONDOWN: onRButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0;
		case WM_CAPTURECHANGED:
			if ((HWND)lp != hwnd_ && drag_ != Drag::None) {
				const Drag d = drag_;
				drag_ = Drag::None;
				if (d == Drag::Point) endPointDrag();
				if (d == Drag::HScroll || d == Drag::VScroll) frozen_.reset();
				if (d == Drag::Number && dragMoved_) commit();
				InvalidateRect(hwnd_, nullptr, FALSE);
			}
			return 0;
		case WM_MOUSEWHEEL: {
			POINT pt{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
			ScreenToClient(hwnd_, &pt);
			if (!inRect(rcCanvas_, pt.x, pt.y)) return 0;
			const int delta = GET_WHEEL_DELTA_WPARAM(wp);
			const WORD keys = GET_KEYSTATE_WPARAM(wp);
			if (keys & MK_CONTROL) {
				zoomAt(pt.x, pt.y, std::pow(1.2, delta / 120.0));
			} else if (keys & MK_SHIFT) {
				if (scrollVisible(true)) viewX_ -= delta / 120.0 * 60 / zoom_;
			} else {
				if (scrollVisible(false)) viewY_ -= delta / 120.0 * 60 / zoom_;
			}
			clampView();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return 0;
		}
		case WM_MOUSEHWHEEL: {
			if (scrollVisible(true)) viewX_ += GET_WHEEL_DELTA_WPARAM(wp) / 120.0 * 60 / zoom_;
			clampView();
			InvalidateRect(hwnd_, nullptr, FALSE);
			return 0;
		}
		case WM_KEYDOWN:
			if (wp == VK_ESCAPE) {
				if (drag_ != Drag::None) return 0;
				if (drawer_) {
					cancelDrawing();
				} else if (selRegion_ >= 0) {
					selRegion_ = selPoint_ = -1;
					layout();
					InvalidateRect(hwnd_, nullptr, FALSE);
				}
				return 0;
			}
			if ((wp == 'Z' || wp == 'Y') && (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000)) {
				if (wp == 'Z') {
					undo();
				} else {
					redo();
				}
				return 0;
			}
			break;
		case WM_AC_RELOAD:
			if (drag_ != Drag::None || editingWidget_ != (size_t)-1) {
				pendingReload_ = true;
			} else {
				reload();
			}
			if (wp) requestImage();
			return 0;
		case WM_AC_IMAGE: takeImage(); return 0;
		case WM_AC_UNDO:
			if (wp) {
				redo();
			} else {
				undo();
			}
			return 0;
		case WM_CLOSE: DestroyWindow(hwnd_); return 0;
		case WM_DESTROY: {
			setCaptureSlot(target_.effectId, nullptr);
			g_editors.erase(target_.effectId);
			updateKeyboardHook();
			if (memDC_) {
				SelectObject(memDC_, memOld_);
				DeleteObject(memBmp_);
				DeleteDC(memDC_);
				memDC_ = nullptr;
			}
			return 0;
		}
		case WM_NCDESTROY: {
			SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
			delete this;
			return 0;
		}
	}
	return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace

// ===========================================================================
bool registerEditorClass() {
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.style = CS_DBLCLKS;
	wc.lpfnWndProc = &Editor::wndProc;
	wc.hInstance = g_hinst;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = nullptr;
	wc.lpszClassName = kClassName;
	return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void openEditor(const TargetRef& target) {
	auto it = g_editors.find(target.effectId);
	if (it != g_editors.end()) {
		HWND h = it->second->hwnd();
		if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
		SetForegroundWindow(h);
		return;
	}
	auto* ed = new Editor(target);
	g_editors[target.effectId] = ed;
	if (!ed->create()) {
		g_editors.erase(target.effectId);
		delete ed;
		logWarn(L"設定ウィンドウを作成できませんでした");
	}
	updateKeyboardHook();
}

// 本体のショートカット処理より先に Ctrl+Z / Ctrl+Y を受け取るため、メインスレッドにキーボードフックを置く
HHOOK g_kbHook = nullptr;

LRESULT CALLBACK keyboardHook(int code, WPARAM wp, LPARAM lp) {
	if (code == HC_ACTION && (wp == 'Z' || wp == 'Y') && (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000) &&
		!(GetKeyState(VK_MENU) & 0x8000)) {
		HWND fg = GetForegroundWindow();
		for (auto& kv : g_editors) {
			if (kv.second->hwnd() != fg) continue;
			if (GetFocus() == kv.second->editControl()) break;  // 数値の入力中は入力欄の取り消し
			const bool keyDown = !(lp & 0x80000000);
			const bool repeat = (lp & 0x40000000) != 0;
			if (keyDown && !repeat) PostMessageW(fg, WM_AC_UNDO, wp == 'Y' ? 1 : 0, 0);
			return 1;  // 本体の「元に戻す」「やり直し」には渡さない
		}
	}
	return CallNextHookEx(g_kbHook, code, wp, lp);
}

void updateKeyboardHook() {
	if (!g_editors.empty() && !g_kbHook) {
		g_kbHook = SetWindowsHookExW(WH_KEYBOARD, keyboardHook, nullptr, GetCurrentThreadId());
	} else if (g_editors.empty() && g_kbHook) {
		UnhookWindowsHookEx(g_kbHook);
		g_kbHook = nullptr;
	}
}

void reloadAllEditors(bool frameChanged) {
	for (auto& kv : g_editors) PostMessageW(kv.second->hwnd(), WM_AC_RELOAD, frameChanged ? 1 : 0, 0);
}

void closeAllEditors() {
	std::vector<HWND> hs;
	for (auto& kv : g_editors) hs.push_back(kv.second->hwnd());
	for (HWND h : hs) DestroyWindow(h);
}

}  // namespace ac
