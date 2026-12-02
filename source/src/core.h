// 領域切り抜き for AviUtl2 - 計算部分 (AviUtl2 に依存しない。YMM4 版の AreaCut.Core と同じ決まり)
#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace ac {

// 画像の座標の点 (px。画像の中心が原点、X は右・Y は下が正)
struct Pt {
	double x = 0, y = 0;
};
inline Pt operator+(Pt a, Pt b) { return { a.x + b.x, a.y + b.y }; }
inline Pt operator-(Pt a, Pt b) { return { a.x - b.x, a.y - b.y }; }
inline Pt operator*(Pt a, double s) { return { a.x * s, a.y * s }; }
inline bool operator==(Pt a, Pt b) { return a.x == b.x && a.y == b.y; }

using Ring = std::vector<Pt>;

// 四角 (左上と右下)
struct Rect {
	double l = 0, t = 0, r = 0, b = 0;
	bool empty() const { return !(r > l) || !(b > t); }
	Rect expanded(double m) const { return { l - m, t - m, r + m, b + m }; }
	Rect intersect(const Rect& o) const;
};

// ---- 幾何 ----
constexpr double kDegenerateArea = 1e-6;
double signedArea(const Ring& pts);  // Y 下向きの座標で時計回りが正
bool isDegenerate(const Ring& pts);  // 点が 3 つ未満か、面積が 0
int windingNumber(const Ring& pts, double x, double y);
inline bool contains(const Ring& pts, double x, double y) { return windingNumber(pts, x, y) != 0; }
bool containsAny(const std::vector<Ring>& regions, double x, double y);

struct SegHit {
	double distance = 0, t = 0;
	Pt point;
};
SegHit distanceToSegment(Pt p, Pt a, Pt b);

// 線の当たり判定 (最後の点から最初の点へ戻る線を含む)。segment 番目の点 → 次の点の線
struct LineHit {
	int segment = -1;
	double t = 0;
	Pt point;
	double distance = 0;
	int insertIndex() const { return segment + 1; }
};
std::optional<LineHit> hitLine(const Ring& pts, Pt p, double tolerance);
int hitPoint(const Ring& pts, Pt p, double tolerance);  // なければ -1
Rect bounds(const Ring& pts);
double round01(double v);  // 0.1px 単位に丸める (0 から遠い方へ)
inline Pt round01(Pt p) { return { round01(p.x), round01(p.y) }; }

// ---- 編集の決まり (YMM4 版 EditRules と同じ) ----
enum class EraseSide : int { Inside = 0, Outside = 1 };          // 領域反転 オフ / オン
enum class BlurPlacement : int { Inside = 0, Outside = 1, Both = 2 };  // 設定の値。足すときは末尾に
enum class DeleteAction { None, RemovePoint, RemoveRegion };

constexpr int kMaxRegions = 32;
constexpr int kMaxPoints = 256;
constexpr int kMinPoints = 3;
constexpr double kPointHitRadiusScreen = 10;  // 点の当たり判定 (画面の px)
constexpr double kLineHitToleranceScreen = 6;  // 線のクリックで点を足す範囲 (画面の px)

inline bool canAddRegion(int regionCount) { return regionCount < kMaxRegions; }
inline bool canInsertPoint(int pointCount) { return pointCount < kMaxPoints; }
// 「－」: 点が 3 つより多ければその点、3 つ以下なら領域ごと
inline DeleteAction onMinus(int pointCount) { return pointCount > kMinPoints ? DeleteAction::RemovePoint : DeleteAction::RemoveRegion; }
// 右クリック: 点が 3 つより多ければその点、3 つ以下なら何もしない
inline DeleteAction onRightClick(int pointCount) { return pointCount > kMinPoints ? DeleteAction::RemovePoint : DeleteAction::None; }

// 「＋」のあと、クリックで点を置いて領域を作る途中の状態
class RegionDrawer {
public:
	enum class Result { Added, Closed, Ignored };
	const Ring& points() const { return points_; }
	bool isClosed() const { return closed_; }
	const Ring& closed() const { return points_; }  // 閉じた後の点
	// p は画像の px、firstPointTolerance は最初の点を押したとみなす距離 (画像の px)
	Result click(Pt p, double firstPointTolerance);
	// ダブルクリック (1回目のクリックで置いた点はそのまま。重なった点は取り除く)
	Result doubleClick();

private:
	Ring points_;
	bool closed_ = false;
};

// ---- ぼかし方ごとのマスクの作り方 (YMM4 版 MaskShaping と同じ) ----
//   内側：clamp(2·blur(m, w/2) − 1)　外側：clamp(2·blur(m, w/2))　両側：blur(m, w/4)
double blurSigma(BlurPlacement p, double width);
void blurRemap(BlurPlacement p, double width, double& scale, double& offset);
double applyRemap(double blurred, double scale, double offset);
double eraseAmount(EraseSide side, double shapedMask, double strength);

// ---- CPU の参照 (YMM4 版 ReferenceMask と同じ) ----
// 領域の和の被覆率。画素 (i, j) は [left + i·cell, left + (i+1)·cell) × [top + j·cell, …)。1画素を ss×ss に分けて数える
std::vector<float> coverage(const std::vector<Ring>& regions, double left, double top, int w, int h, double cell = 1.0, int ss = 4);
// ガウスのぼかし (縦横に分ける。範囲の外は 0。核の半径は ceil(3σ)、核全体で正規化)
std::vector<float> gaussianBlur(const std::vector<float>& src, int w, int h, double sigma);
inline int blurRadius(double sigma) { return sigma > 0 ? (int)std::ceil(sigma * 3) : 0; }
// 画像 (left, top, w, h。1画素 1px) の画素ごとの消す量 e
std::vector<float> eraseMask(const std::vector<Ring>& regions, EraseSide side, BlurPlacement placement, double width, double strength,
							 double left, double top, int w, int h, int ss = 4);

// ---- GPU で使うマスクの範囲と解像度 ----
// 塗る範囲は「領域を囲む四角」と「画像を囲む四角」の重なりを margin だけ広げたもの。
// 1 マスク画素の大きさ cell は baseCell × 2^k で、マスク上のぼかしの σ が 16 画素以下になるようにする。
// margin は 50·cell (σ ≤ 16·cell なので 3σ に足りる) で、幅を動かしても cell の段が変わらなければ同じ範囲になる。
constexpr double kMaxMaskSigma = 16.0;
constexpr int kMaxMaskSide = 4096;
struct MaskPlan {
	bool empty = true;     // 塗る範囲がない (マスクは全部 0)
	double left = 0, top = 0, cell = 1;  // マスクの左上 (領域の座標) と 1 画素の大きさ
	int w = 0, h = 0;
	double sigma = 0;      // マスク上のぼかしの σ (画素)
	int radius = 0;        // 核の半径 (画素)
	double scale = 1, offset = 0;  // ぼかした後に掛ける倍率と足す値
	uint64_t key = 0;      // 領域・範囲・解像度から作ったキー (塗りの使い回し用)
};
// regionBounds : 有効な領域を囲む四角、objectBounds : 画像を囲む四角 (領域の座標)
// alignX, alignY : マスクの格子をそろえる位置 (画像の左上。そろえると cell = 1 で画素の中心が一致する)
// グループ制御で配下のオブジェクトが縮小されているとき、マスクの 1 画素を画像の 1 画素より小さくする (2 の累乗)
inline double baseCellForScale(double s) { return !(s > 0) || s >= 1 ? 1.0 : std::max(1.0 / 64, std::pow(2.0, std::floor(std::log2(s)))); }
MaskPlan planMask(const std::vector<Ring>& regions, const Rect& objectBounds, BlurPlacement placement, double width, double baseCell,
				  double alignX, double alignY);
// GPU の「消す」シェーダーと同じ読み方 (マスク画素の中心が i + 0.5。外は 0。線形補間)
double sampleMask(const std::vector<float>& mask, int w, int h, double qx, double qy);
// GPU の手順を CPU でまねる (テスト用)。toRegion : 画像の画素の中心 (px、中心が原点) → 領域の座標
template <class F>
std::vector<float> emulateGpu(const std::vector<Ring>& regions, EraseSide side, BlurPlacement placement, double width, double strength, int w,
							  int h, double baseCell, F toRegion, const Rect& objectBounds, double alignX, double alignY, MaskPlan* planOut = nullptr);

// ---- グループ制御用 : オブジェクトの画像座標 → グループの座標 (パペット変形 for AviUtl2 と同じ) ----
//   グループ座標 = (x, y) + R(rz) * S(sx, sy) * (画像座標 − (cx, cy))   rz は度
struct Xform2D {
	double x = 0, y = 0, cx = 0, cy = 0, rz = 0, sx = 1, sy = 1;
	Pt apply(Pt u) const;
	Pt inverse(Pt g) const;
	bool isIdentity() const { return x == 0 && y == 0 && cx == 0 && cy == 0 && rz == 0 && sx == 1 && sy == 1; }
	// 画像 (w×h) を囲む四角 (変換後)
	Rect imageBounds(int w, int h) const;
};

uint64_t fnv1a(uint64_t h, const void* p, size_t n);
constexpr uint64_t kFnvBasis = 1469598103934665603ull;

}  // namespace ac

#include <cmath>

namespace ac {
template <class F>
std::vector<float> emulateGpu(const std::vector<Ring>& regions, EraseSide side, BlurPlacement placement, double width, double strength, int w,
							  int h, double baseCell, F toRegion, const Rect& objectBounds, double alignX, double alignY, MaskPlan* planOut) {
	std::vector<float> e((size_t)w * h, 0.0f);
	std::vector<Ring> valid;
	for (auto& r : regions)
		if (!isDegenerate(r)) valid.push_back(r);
	if (valid.empty() || !(strength > 0)) return e;
	const MaskPlan plan = planMask(valid, objectBounds, placement, width, baseCell, alignX, alignY);
	if (planOut) *planOut = plan;
	std::vector<float> m;
	if (!plan.empty) {
		m = coverage(valid, plan.left, plan.top, plan.w, plan.h, plan.cell);
		for (auto& v : m) v = std::round(v * 255.0f) / 255.0f;  // 8bit で GPU に送る
		if (plan.sigma > 0) m = gaussianBlur(m, plan.w, plan.h, plan.sigma);
	}
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const Pt u{ x + 0.5 - w / 2.0, y + 0.5 - h / 2.0 };
			const Pt p = toRegion(u);
			double v = 0;
			if (!plan.empty) v = sampleMask(m, plan.w, plan.h, (p.x - plan.left) / plan.cell, (p.y - plan.top) / plan.cell);
			const double shaped = applyRemap(v, plan.scale, plan.offset);
			e[(size_t)y * w + x] = (float)eraseAmount(side, shaped, strength);
		}
	}
	return e;
}
}  // namespace ac
