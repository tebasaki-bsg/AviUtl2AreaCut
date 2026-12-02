// 領域切り抜き for AviUtl2 - 計算部分のテスト (Linux などで動く)
// YMM4 版 (AreaCut.Tests) と同じ確認に、保存の形と GPU の手順 (マスクの範囲・解像度・読み方) の確認を足したもの
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <stdexcept>
#include <string>

#include "core.h"
#include "model.h"

using namespace ac;

static int passed = 0, failed = 0;

static void run(const char* name, const std::function<void()>& f) {
	try {
		f();
		passed++;
		std::printf("[ok] %s\n", name);
	} catch (const std::exception& e) {
		failed++;
		std::printf("[NG] %s: %s\n", name, e.what());
	}
}
static void check(bool c, const std::string& msg) {
	if (!c) throw std::runtime_error(msg);
}
static void near(double a, double b, double tol, const std::string& msg) {
	if (!(std::fabs(a - b) <= tol)) throw std::runtime_error(msg + ": " + std::to_string(a) + " と " + std::to_string(b) + " の差が " + std::to_string(tol) + " を超えた");
}

static Ring square(double x0, double y0, double x1, double y1) { return { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } }; }
static Ring pentagram(double cx, double cy, double r) {
	Ring p(5);
	for (int i = 0; i < 5; i++) {
		const double a = -M_PI / 2 + i * 2 * (2 * M_PI / 5);
		p[i] = { cx + r * std::cos(a), cy + r * std::sin(a) };
	}
	return p;
}

// ---- 幾何・編集 (YMM4 版と同じ) ----
static void insideSquare() {
	auto sq = square(-10, -10, 10, 10);
	check(contains(sq, 0, 0), "中心が内側でない");
	check(!contains(sq, 11, 0), "外が内側になった");
	check(signedArea(sq) > 0, "時計回り (Y 下向き) で正にならない");
	near(std::fabs(signedArea(sq)), 400, 1e-9, "面積");
}

static void selfIntersectingStar() {
	auto star = pentagram(0, 0, 50);
	check(std::abs(windingNumber(star, 0, 0)) == 2, "星の中心の巻き数が 2 でない");
	check(contains(star, 0, -40), "星の先が内側でない");
	check(!contains(star, 49, 49), "星の外が内側になった");
	auto cov = coverage({ star }, -1, -1, 2, 2);
	check(cov[0] > 0.99f && cov[3] > 0.99f, "星の中心が塗られていない");
}

static void oppositeOrientationUnion() {
	auto a = square(-10, -10, 10, 10);
	auto b = square(0, 0, 20, 20);
	std::reverse(b.begin(), b.end());
	check(signedArea(a) * signedArea(b) < 0, "向きが反対になっていない");
	check(containsAny({ a, b }, 5, 5), "重なりが内側でない");
	for (float c : coverage({ a, b }, 4, 4, 2, 2)) check(c > 0.99f, "重なりが打ち消された");
}

static void degenerate() {
	Ring line = { { 0, 0 }, { 10, 10 }, { 20, 20 } };
	check(isDegenerate(line), "一直線が面積 0 にならない");
	check(isDegenerate({ { 0, 0 }, { 5, 5 } }), "2 点が面積 0 にならない");
	for (float v : eraseMask({ line }, EraseSide::Outside, BlurPlacement::Both, 10, 1, -5, -5, 30, 30)) check(v == 0, "面積 0 の領域で消えた");
}

static void lineHitAndInsert() {
	auto sq = square(0, 0, 100, 100);
	auto h = hitLine(sq, { 50, 3 }, 6);
	check(h && h->segment == 0 && h->insertIndex() == 1, "上の辺に当たらない");
	near(h->point.x, 50, 1e-9, "足す位置の X");
	near(h->point.y, 0, 1e-9, "足す位置の Y");
	auto back = hitLine(sq, { -4, 50 }, 6);
	check(back && back->segment == 3 && back->insertIndex() == 4, "戻る線に当たらない");
	check(!hitLine(sq, { 50, 7 }, 6), "6px を超えても当たった");
	check(hitLine(sq, { 50, 6 }, 6).has_value(), "ちょうど 6px で当たらない");
}

static void pointHit() {
	auto sq = square(0, 0, 100, 100);
	check(hitPoint(sq, { 3, 4 }, 10) == 0, "近くの点に当たらない");
	check(hitPoint(sq, { 50, 50 }, 10) == -1, "遠いのに当たった");
	Ring close = { { 0, 0 }, { 6, 0 }, { 3, 10 } };
	check(hitPoint(close, { 4.5, 0 }, 10) == 1, "一番近い点を選ばない");
}

static void deleteRules() {
	check(onMinus(4) == DeleteAction::RemovePoint, "4 点で「－」が点の削除にならない");
	check(onMinus(3) == DeleteAction::RemoveRegion, "3 点で「－」が領域の削除にならない");
	check(onRightClick(4) == DeleteAction::RemovePoint, "4 点で右クリックが点の削除にならない");
	check(onRightClick(3) == DeleteAction::None, "3 点で右クリックが何かした");
	check(canAddRegion(31) && !canAddRegion(32), "領域の上限が 32 でない");
	check(canInsertPoint(255) && !canInsertPoint(256), "点の上限が 256 でない");
}

static void drawer() {
	RegionDrawer d;
	check(d.click({ 0, 0 }, 5) == RegionDrawer::Result::Added, "1 点目");
	check(d.click({ 50, 0 }, 5) == RegionDrawer::Result::Added, "2 点目");
	check(d.click({ 1, 1 }, 5) == RegionDrawer::Result::Ignored, "2 点で閉じた");
	check(d.points().size() == 2, "2 点のときに最初の点を押して点が増えた");
	check(d.click({ 50, 50 }, 5) == RegionDrawer::Result::Added, "3 点目");
	check(d.click({ 2, -2 }, 5) == RegionDrawer::Result::Closed, "最初の点で閉じない");
	check(d.closed().size() == 3, "閉じた領域の点が 3 つでない");
	check(d.click({ 9, 9 }, 5) == RegionDrawer::Result::Ignored, "閉じた後に点が増えた");

	RegionDrawer e;
	e.click({ 0, 0 }, 5);
	e.click({ 50, 0 }, 5);
	e.click({ 50, 50 }, 5);
	check(e.doubleClick() == RegionDrawer::Result::Closed && e.closed().size() == 3, "ダブルクリックで閉じない");
	RegionDrawer f;
	f.click({ 0, 0 }, 5);
	f.click({ 50, 0 }, 5);
	check(f.doubleClick() == RegionDrawer::Result::Ignored, "2 点でダブルクリックが閉じた");

	RegionDrawer g;
	RegionDrawer::Result last = RegionDrawer::Result::Ignored;
	for (int i = 0; i < kMaxPoints; i++) {
		const double a = i * 2 * M_PI / kMaxPoints;
		last = g.click({ 500 * std::cos(a), 500 * std::sin(a) }, 1);
	}
	check(last == RegionDrawer::Result::Closed && g.closed().size() == 256, "256 点で閉じない");
}

static void rounding() {
	check(round01(1.24) == 1.2 && round01(1.25) == 1.3 && round01(-1.25) == -1.3, "0.1px の丸め");
	RegionDrawer d;
	d.click({ 3.14159, -2.71828 }, 1);
	check(d.points()[0] == Pt{ 3.1, -2.7 }, "置いた点が丸められない");
}

// ---- マスク (YMM4 版と同じ) ----
static void coverageAntialias() {
	auto cov = coverage({ square(-10, -10, 0.5, 10) }, 0, 0, 1, 1);
	near(cov[0], 0.5, 1e-6, "半分覆う画素の被覆率");
	for (float c : coverage({ square(-10, -10, 10, 10) }, -2, -2, 4, 4)) near(c, 1, 1e-6, "中の画素の被覆率");
	// 1 画素の大きさが 2 のとき
	auto c2 = coverage({ square(-10, -10, 1, 10) }, 0, 0, 1, 1, 2.0);
	near(c2[0], 0.5, 1e-6, "大きさ 2 の画素の被覆率");
}

static void eraseBasics() {
	auto region = square(-10, -10, 10, 10);
	auto e = eraseMask({ region }, EraseSide::Inside, BlurPlacement::Both, 0, 1, -32, -32, 64, 64);
	check(e[32 * 64 + 32] == 1 && e[2 * 64 + 2] == 0, "内側を消す");
	e = eraseMask({ region }, EraseSide::Outside, BlurPlacement::Both, 0, 1, -32, -32, 64, 64);
	check(e[32 * 64 + 32] == 0 && e[2 * 64 + 2] == 1, "外側を消す");
	e = eraseMask({ region }, EraseSide::Inside, BlurPlacement::Both, 0, 0.5, -32, -32, 64, 64);
	near(e[32 * 64 + 32], 0.5, 1e-6, "強さ 50%");
	for (float v : eraseMask({ region }, EraseSide::Inside, BlurPlacement::Both, 8, 0, -32, -32, 64, 64)) check(v == 0, "強さ 0 で消えた");
	for (float v : eraseMask({}, EraseSide::Outside, BlurPlacement::Both, 0, 1, -8, -8, 16, 16)) check(v == 0, "領域がないのに消えた");
}

static void blurPlacements() {
	const double w = 24;
	auto region = square(-1000, -1000, 0, 1000);
	auto shaped = [&](BlurPlacement p, double x) { return (double)eraseMask({ region }, EraseSide::Inside, p, w, 1, x - 0.5, -0.5, 1, 1, 8)[0]; };
	near(shaped(BlurPlacement::Both, 0), 0.5, 0.02, "両側：線の上は半分");
	check(shaped(BlurPlacement::Inside, 0) < 0.02, "内側：線の上はほぼ 0");
	check(shaped(BlurPlacement::Outside, 0) > 0.98, "外側：線の上はほぼ 1");
	check(shaped(BlurPlacement::Inside, -w) > 0.95, "内側：内へ幅だけ進むとほぼ消える");
	check(shaped(BlurPlacement::Inside, +w) == 0, "内側：外は消えない");
	check(shaped(BlurPlacement::Outside, +w) < 0.05, "外側：外へ幅だけ進むとほぼ消えない");
	check(shaped(BlurPlacement::Outside, -w) == 1, "外側：内は全部消える");
	check(shaped(BlurPlacement::Both, -w / 2) > 0.97 && shaped(BlurPlacement::Both, w / 2) < 0.03, "両側：±幅/2 でほぼ切り替わる");
}

// ---- 保存の形 ----
static void serializeRoundTrip() {
	Doc d;
	for (int k = 0; k < kMaxRegions; k++) {
		AreaRegion r;
		r.enabled = (k % 3) != 0;
		for (int i = 0; i < kMaxPoints; i++) r.points.push_back({ (float)(k * 10.5 + i), (float)(-i * 0.1) });
		d.regions.push_back(r);
	}
	auto blob = serialize(d);
	check(blob.size() <= kMaxBlob, "上限まで使うと保存できる大きさを超える");
	std::printf("      上限まで使ったときの保存の大きさ: %zu バイト\n", blob.size());
	Doc e;
	check(deserialize(blob.data(), blob.size(), e) && e == d, "読み直すと違う");
	check(!deserialize(blob.data(), 3, e), "壊れたデータを読んだ");
	check(!deserialize(nullptr, 0, e), "空のデータを読んだ");
	// 切り詰めたデータは読まない
	check(!deserialize(blob.data(), blob.size() - 1, e), "途中で切れたデータを読んだ");
	// 3 点未満の領域・33 個目以降は取り除く
	Doc f;
	f.regions.push_back({ true, { { 0, 0 }, { 1, 0 } } });
	for (int k = 0; k < 40; k++) f.regions.push_back({ true, { { 0, 0 }, { 10, 0 }, { 0, 10 } } });
	auto b2 = serialize(f);
	Doc g;
	check(deserialize(b2.data(), b2.size(), g) && (int)g.regions.size() == kMaxRegions, "上限で切り詰めない");
}

// ---- GPU の手順 (マスクの範囲・解像度・読み方) を CPU でまねて、参照と比べる ----
static double maxDiff(const std::vector<float>& a, const std::vector<float>& b) {
	double m = 0;
	for (size_t i = 0; i < a.size(); i++) m = std::max(m, (double)std::fabs(a[i] - b[i]));
	return m;
}

static void gpuMatchesReference() {
	const int W = 160, H = 120;
	std::vector<Ring> regions = { pentagram(10, 0, 50), square(-70, -20, -30, 40) };
	const Rect obj{ -W / 2.0, -H / 2.0, W / 2.0, H / 2.0 };
	auto id = [](Pt u) { return u; };
	struct Case {
		BlurPlacement p;
		double width;
		EraseSide side;
		double tol;
	} cases[] = {
		{ BlurPlacement::Both, 0, EraseSide::Inside, 1.0 / 255 + 1e-6 },  // くっきり：8bit の丸め以外は同じ
		{ BlurPlacement::Both, 0, EraseSide::Outside, 1.0 / 255 + 1e-6 },
		{ BlurPlacement::Both, 24, EraseSide::Inside, 0.005 },  // σ = 6 (マスクの解像度は等倍)
		{ BlurPlacement::Inside, 24, EraseSide::Inside, 0.01 },  // σ = 12 (1/2 の解像度)
		{ BlurPlacement::Outside, 40, EraseSide::Outside, 0.01 },
		{ BlurPlacement::Both, 200, EraseSide::Inside, 0.01 },  // σ = 50 (1/8)
		{ BlurPlacement::Inside, 500, EraseSide::Outside, 0.01 },  // σ = 250 (1/32)
	};
	for (auto& c : cases) {
		auto ref = eraseMask(regions, c.side, c.p, c.width, 0.8, -W / 2.0, -H / 2.0, W, H);
		MaskPlan plan;
		auto gpu = emulateGpu(regions, c.side, c.p, c.width, 0.8, W, H, 1.0, id, obj, -W / 2.0, -H / 2.0, &plan);
		const double d = maxDiff(ref, gpu);
		std::printf("      幅 %.0f・ぼかし方 %d・反転 %d：マスク %d×%d (1 画素 %.0fpx、σ %.2f)、参照との差 最大 %.4f\n", c.width, (int)c.p, (int)c.side, plan.w,
					plan.h, plan.cell, plan.sigma, d);
		check(d <= c.tol, "参照との差が大きい");
		check(plan.sigma <= kMaxMaskSigma + 1e-9, "マスク上の σ が 16 を超えた");
	}
}

static void maskRangeIsLimited() {
	// 領域が画像よりずっと大きくても、マスクは画像の周りだけ
	std::vector<Ring> regions = { square(-100000, -100000, 100000, 3) };
	const Rect obj{ -50, -50, 50, 50 };
	auto plan = planMask(regions, obj, BlurPlacement::Both, 0, 1.0, -50, -50);
	check(!plan.empty && plan.w <= 100 + 2 * 50 && plan.h <= 100 + 2 * 50, "マスクが画像の周りに収まらない");
	// 領域が画像から遠いと、マスクは空 (反転なら全部消える)
	std::vector<Ring> far = { square(1000, 1000, 1100, 1100) };
	auto e = emulateGpu(far, EraseSide::Outside, BlurPlacement::Both, 0, 1, 10, 10, 1.0, [](Pt u) { return u; }, Rect{ -5, -5, 5, 5 }, -5, -5);
	for (float v : e) check(v == 1, "遠い領域で反転のときに全部消えない");
	auto ref = eraseMask(far, EraseSide::Outside, BlurPlacement::Both, 0, 1, -5, -5, 10, 10);
	check(maxDiff(e, ref) == 0, "遠い領域で参照と違う");
	// 幅を少し動かしても、解像度の段が同じなら塗る範囲は同じ (塗り直さない)
	std::vector<Ring> r1 = { square(-10, -10, 10, 10) };
	auto a = planMask(r1, obj, BlurPlacement::Both, 10, 1.0, -50, -50);
	auto b = planMask(r1, obj, BlurPlacement::Both, 20, 1.0, -50, -50);
	check(a.key == b.key, "幅を動かすと塗り直しになる");
	// とても大きな画像は 4096 画素に収める
	auto big = planMask({ square(-20000, -20000, 20000, 20000) }, Rect{ -20000, -20000, 20000, 20000 }, BlurPlacement::Both, 0, 1.0, 0, 0);
	check(big.w <= kMaxMaskSide && big.h <= kMaxMaskSide, "マスクが 4096 を超えた");
}

static void groupTransform() {
	// グループ制御：配下のオブジェクト (回転・拡大・移動) の画素を、グループの座標の領域で切る
	std::vector<Ring> regions = { pentagram(0, 0, 80) };
	Xform2D xf;
	xf.x = 30;
	xf.y = -10;
	xf.rz = 33;
	xf.sx = 1.5;
	xf.sy = 0.8;
	xf.cx = 5;
	xf.cy = -3;
	const int W = 120, H = 90;
	const Rect obj = xf.imageBounds(W, H);
	const double base = baseCellForScale(std::min(std::fabs(xf.sx), std::fabs(xf.sy)));
	for (double width : { 0.0, 16.0 }) {
		auto gpu = emulateGpu(regions, EraseSide::Inside, BlurPlacement::Both, width, 1, W, H, base, [&](Pt u) { return xf.apply(u); }, obj, 0, 0);
		double worst = 0;
		for (int y = 0; y < H; y += 7)
			for (int x = 0; x < W; x += 7) {
				const Pt g = xf.apply({ x + 0.5 - W / 2.0, y + 0.5 - H / 2.0 });
				const double ref = eraseMask(regions, EraseSide::Inside, BlurPlacement::Both, width, 1, g.x - 0.5, g.y - 0.5, 1, 1)[0];
				worst = std::max(worst, std::fabs(ref - gpu[(size_t)y * W + x]));
			}
		std::printf("      幅 %.0f：グループの座標の参照との差 最大 %.4f\n", width, worst);
		// くっきりのときは、画素の中心とマスクの画素がそろわないので線の上で最大 0.5 ほど違う (線形補間)
		check(worst <= (width > 0 ? 0.03 : 0.55), "グループの座標の参照と違う");
	}
	// 往復
	const Pt u{ 12.3, -45.6 };
	const Pt back = xf.inverse(xf.apply(u));
	near(back.x, u.x, 1e-9, "往復の X");
	near(back.y, u.y, 1e-9, "往復の Y");
}

static void speed() {
	std::vector<Ring> regions;
	std::mt19937 rnd(1);
	for (int k = 0; k < kMaxRegions; k++) {
		Ring pts(kMaxPoints);
		const double cx = (int)(rnd() % 1600) - 800, cy = (int)(rnd() % 900) - 450, r = 40 + rnd() % 160;
		for (int i = 0; i < kMaxPoints; i++) {
			const double a = i * 2 * M_PI / kMaxPoints, rr = r * (1 + 0.2 * std::sin(a * 7));
			pts[i] = { cx + rr * std::cos(a), cy + rr * std::sin(a) };
		}
		regions.push_back(pts);
	}
	const auto t0 = std::chrono::steady_clock::now();
	auto plan = planMask(regions, Rect{ -960, -540, 960, 540 }, BlurPlacement::Both, 0, 1.0, -960, -540);
	auto cov = coverage(regions, plan.left, plan.top, plan.w, plan.h, plan.cell);
	const auto t1 = std::chrono::steady_clock::now();
	std::printf("      1920×1080 に 256 点の領域 32 個を塗る (CPU): %.1f ms（マスク %d×%d）\n",
				std::chrono::duration<double, std::milli>(t1 - t0).count(), plan.w, plan.h);
	check(!cov.empty(), "塗れない");
}

int main() {
	run("四角の内外", insideSquare);
	run("自分と交差した輪（星形）の中心も内側", selfIntersectingStar);
	run("向きが反対の領域の重なりも消す（和）", oppositeOrientationUnion);
	run("面積 0・点が 3 つ未満の領域は何もしない", degenerate);
	run("線の当たり判定（戻る線を含む）と点を足す位置", lineHitAndInsert);
	run("点の当たり判定（半径内で一番近い点）", pointHit);
	run("点・領域を消す決まりと上限", deleteRules);
	run("クリックで描く（最初の点・ダブルクリック・256 点で閉じる）", drawer);
	run("0.1px に丸める", rounding);
	run("被覆率とアンチエイリアス", coverageAntialias);
	run("内側・外側を消す・強さ・領域なし", eraseBasics);
	run("ぼかし方 3 つの帯の位置", blurPlacements);
	run("保存の形（往復・上限・壊れたデータ）", serializeRoundTrip);
	run("GPU の手順が参照と同じ結果になる", gpuMatchesReference);
	run("マスクの範囲（画像の周りだけ・遠い領域・幅を動かしたとき・上限）", maskRangeIsLimited);
	run("グループ制御（回転・拡大・移動したオブジェクト）", groupTransform);
	run("速さ", speed);
	std::printf("\n%d 件成功, %d 件失敗\n", passed, failed);
	return failed == 0 ? 0 : 1;
}
