// 領域切り抜き for AviUtl2 - 計算部分
#include "core.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ac {

Rect Rect::intersect(const Rect& o) const { return { std::max(l, o.l), std::max(t, o.t), std::min(r, o.r), std::min(b, o.b) }; }

double signedArea(const Ring& pts) {
	const size_t n = pts.size();
	if (n < 3) return 0;
	double s = 0;
	for (size_t i = 0; i < n; i++) {
		const Pt a = pts[i], b = pts[(i + 1) % n];
		s += a.x * b.y - b.x * a.y;
	}
	return s / 2;
}

bool isDegenerate(const Ring& pts) { return pts.size() < 3 || std::fabs(signedArea(pts)) <= kDegenerateArea; }

static double cross(Pt a, Pt b, double x, double y) { return (b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y); }

int windingNumber(const Ring& pts, double x, double y) {
	const size_t n = pts.size();
	if (n < 3) return 0;
	int wn = 0;
	for (size_t i = 0; i < n; i++) {
		const Pt a = pts[i], b = pts[(i + 1) % n];
		if (a.y <= y) {
			if (b.y > y && cross(a, b, x, y) > 0) wn++;
		} else {
			if (b.y <= y && cross(a, b, x, y) < 0) wn--;
		}
	}
	return wn;
}

bool containsAny(const std::vector<Ring>& regions, double x, double y) {
	for (auto& r : regions)
		if (!isDegenerate(r) && contains(r, x, y)) return true;
	return false;
}

SegHit distanceToSegment(Pt p, Pt a, Pt b) {
	const Pt ab = b - a;
	const double len2 = ab.x * ab.x + ab.y * ab.y;
	const Pt ap = p - a;
	const double t = len2 <= 0 ? 0 : std::clamp((ap.x * ab.x + ap.y * ab.y) / len2, 0.0, 1.0);
	const Pt q = a + ab * t;
	return { std::hypot(p.x - q.x, p.y - q.y), t, q };
}

std::optional<LineHit> hitLine(const Ring& pts, Pt p, double tolerance) {
	const int n = (int)pts.size();
	if (n < 2) return std::nullopt;
	std::optional<LineHit> best;
	const int segments = n == 2 ? 1 : n;
	for (int i = 0; i < segments; i++) {
		const SegHit h = distanceToSegment(p, pts[i], pts[(i + 1) % n]);
		if (h.distance <= tolerance && (!best || h.distance < best->distance)) best = LineHit{ i, h.t, h.point, h.distance };
	}
	return best;
}

int hitPoint(const Ring& pts, Pt p, double tolerance) {
	int best = -1;
	double bestD = std::numeric_limits<double>::max();
	const double tol2 = tolerance * tolerance;
	for (int i = 0; i < (int)pts.size(); i++) {
		const double dx = pts[i].x - p.x, dy = pts[i].y - p.y, d2 = dx * dx + dy * dy;
		if (d2 <= tol2 && d2 < bestD) {
			bestD = d2;
			best = i;
		}
	}
	return best;
}

Rect bounds(const Ring& pts) {
	if (pts.empty()) return {};
	Rect r{ pts[0].x, pts[0].y, pts[0].x, pts[0].y };
	for (auto& p : pts) {
		r.l = std::min(r.l, p.x);
		r.t = std::min(r.t, p.y);
		r.r = std::max(r.r, p.x);
		r.b = std::max(r.b, p.y);
	}
	return r;
}

double round01(double v) { return std::round(v * 10) / 10; }  // std::round は 0 から遠い方へ (C# の AwayFromZero と同じ)

// ---- 描きかけの領域 ----
RegionDrawer::Result RegionDrawer::click(Pt p, double firstPointTolerance) {
	if (closed_) return Result::Ignored;
	p = round01(p);
	if (!points_.empty() && std::hypot(p.x - points_[0].x, p.y - points_[0].y) <= firstPointTolerance) {
		if ((int)points_.size() >= kMinPoints) {
			closed_ = true;
			return Result::Closed;
		}
		return Result::Ignored;  // 3 点未満のうちは閉じない (最初の点に重ねて置くこともしない)
	}
	points_.push_back(p);
	if ((int)points_.size() >= kMaxPoints) {
		closed_ = true;
		return Result::Closed;
	}
	return Result::Added;
}

RegionDrawer::Result RegionDrawer::doubleClick() {
	if (closed_) return Result::Ignored;
	while (points_.size() >= 2 && std::hypot(points_.back().x - points_[points_.size() - 2].x, points_.back().y - points_[points_.size() - 2].y) < 1e-9)
		points_.pop_back();
	if ((int)points_.size() < kMinPoints) return Result::Ignored;
	closed_ = true;
	return Result::Closed;
}

// ---- ぼかし方 ----
double blurSigma(BlurPlacement p, double width) {
	if (!(width > 0)) return 0;
	return p == BlurPlacement::Both ? width / 4 : width / 2;
}

void blurRemap(BlurPlacement p, double width, double& scale, double& offset) {
	scale = 1;
	offset = 0;
	if (!(width > 0)) return;
	if (p == BlurPlacement::Inside) {
		scale = 2;
		offset = -1;
	} else if (p == BlurPlacement::Outside) {
		scale = 2;
		offset = 0;
	}
}

double applyRemap(double blurred, double scale, double offset) { return std::clamp(blurred * scale + offset, 0.0, 1.0); }

double eraseAmount(EraseSide side, double shapedMask, double strength) {
	strength = std::clamp(strength, 0.0, 1.0);
	return side == EraseSide::Inside ? strength * shapedMask : strength * (1 - shapedMask);
}

// ---- 参照 ----
std::vector<float> coverage(const std::vector<Ring>& regions, double left, double top, int w, int h, double cell, int ss) {
	std::vector<const Ring*> list;
	for (auto& r : regions)
		if (!isDegenerate(r)) list.push_back(&r);
	std::vector<float> cov((size_t)std::max(w, 0) * std::max(h, 0), 0.0f);
	if (list.empty() || w <= 0 || h <= 0) return cov;
	const int sw = w * ss;
	std::vector<uint8_t> row(sw);
	struct Cross {
		double x;
		int dir;
	};
	std::vector<Cross> crossings;
	const float unit = 1.0f / (ss * ss);
	const double sub = cell / ss;
	for (int sy = 0; sy < h * ss; sy++) {
		const double y = top + (sy + 0.5) * sub;
		std::fill(row.begin(), row.end(), 0);
		bool any = false;
		for (const Ring* pr : list) {
			const Ring& pts = *pr;
			crossings.clear();
			const size_t n = pts.size();
			for (size_t i = 0; i < n; i++) {
				const Pt a = pts[i], b = pts[(i + 1) % n];
				if (a.y <= y && b.y > y) {
					crossings.push_back({ a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), +1 });
				} else if (b.y <= y && a.y > y) {
					crossings.push_back({ a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), -1 });
				}
			}
			if (crossings.size() < 2) continue;
			std::sort(crossings.begin(), crossings.end(), [](const Cross& p, const Cross& q) { return p.x < q.x; });
			int wn = 0;
			for (size_t k = 0; k + 1 < crossings.size(); k++) {
				wn += crossings[k].dir;
				if (wn == 0) continue;
				// 中心 left + (s + 0.5)·sub が [x0, x1) に入るサンプル
				const double x0 = crossings[k].x, x1 = crossings[k + 1].x;
				int s0 = (int)std::ceil((x0 - left) / sub - 0.5);
				int s1 = (int)std::ceil((x1 - left) / sub - 0.5) - 1;
				s0 = std::max(s0, 0);
				s1 = std::min(s1, sw - 1);
				for (int s = s0; s <= s1; s++) row[s] = 1;
				if (s0 <= s1) any = true;
			}
		}
		if (!any) continue;
		float* dst = cov.data() + (size_t)(sy / ss) * w;
		for (int s = 0; s < sw; s++)
			if (row[s]) dst[s / ss] += unit;
	}
	return cov;
}

std::vector<float> gaussianBlur(const std::vector<float>& src, int w, int h, double sigma) {
	if (!(sigma > 0)) return src;
	const int r = blurRadius(sigma);
	std::vector<float> k(2 * r + 1);
	double sum = 0;
	for (int i = -r; i <= r; i++) {
		const double v = std::exp(-(double)(i * i) / (2 * sigma * sigma));
		k[i + r] = (float)v;
		sum += v;
	}
	for (auto& v : k) v = (float)(v / sum);
	std::vector<float> tmp((size_t)w * h), dst((size_t)w * h);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			double acc = 0;
			for (int i = -r; i <= r; i++) {
				const int xx = x + i;
				if ((unsigned)xx < (unsigned)w) acc += src[(size_t)y * w + xx] * k[i + r];
			}
			tmp[(size_t)y * w + x] = (float)acc;
		}
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			double acc = 0;
			for (int i = -r; i <= r; i++) {
				const int yy = y + i;
				if ((unsigned)yy < (unsigned)h) acc += tmp[(size_t)yy * w + x] * k[i + r];
			}
			dst[(size_t)y * w + x] = (float)acc;
		}
	return dst;
}

std::vector<float> eraseMask(const std::vector<Ring>& regions, EraseSide side, BlurPlacement placement, double width, double strength,
							 double left, double top, int w, int h, int ss) {
	std::vector<Ring> list;
	for (auto& r : regions)
		if (!isDegenerate(r)) list.push_back(r);
	std::vector<float> e((size_t)w * h, 0.0f);
	if (list.empty() || !(strength > 0)) return e;
	const double sigma = blurSigma(placement, width);
	double scale, offset;
	blurRemap(placement, width, scale, offset);
	const int m = sigma > 0 ? blurRadius(sigma) + 1 : 0;
	const int ew = w + 2 * m, eh = h + 2 * m;
	auto cov = coverage(list, left - m, top - m, ew, eh, 1.0, ss);
	auto blurred = gaussianBlur(cov, ew, eh, sigma);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const double b = blurred[(size_t)(y + m) * ew + (x + m)];
			e[(size_t)y * w + x] = (float)eraseAmount(side, applyRemap(b, scale, offset), strength);
		}
	return e;
}

// ---- グループ制御 ----
static double rad(double deg) { return deg * 3.14159265358979323846 / 180.0; }

Pt Xform2D::apply(Pt u) const {
	const double px = (u.x - cx) * sx, py = (u.y - cy) * sy;
	const double c = std::cos(rad(rz)), s = std::sin(rad(rz));
	return { x + c * px - s * py, y + s * px + c * py };
}

Pt Xform2D::inverse(Pt g) const {
	const double dx = g.x - x, dy = g.y - y;
	const double c = std::cos(rad(rz)), s = std::sin(rad(rz));
	const double px = c * dx + s * dy, py = -s * dx + c * dy;
	return { (sx != 0 ? px / sx : 0) + cx, (sy != 0 ? py / sy : 0) + cy };
}

Rect Xform2D::imageBounds(int w, int h) const {
	Rect r{ 1e300, 1e300, -1e300, -1e300 };
	for (int k = 0; k < 4; k++) {
		const Pt c = apply({ (k & 1) ? w / 2.0 : -w / 2.0, (k & 2) ? h / 2.0 : -h / 2.0 });
		r.l = std::min(r.l, c.x);
		r.t = std::min(r.t, c.y);
		r.r = std::max(r.r, c.x);
		r.b = std::max(r.b, c.y);
	}
	return r;
}

// ---- GPU 用の計画 ----
uint64_t fnv1a(uint64_t h, const void* p, size_t n) {
	auto b = (const uint8_t*)p;
	for (size_t i = 0; i < n; i++) {
		h ^= b[i];
		h *= 1099511628211ull;
	}
	return h;
}

MaskPlan planMask(const std::vector<Ring>& regions, const Rect& objectBounds, BlurPlacement placement, double width, double baseCell,
				  double alignX, double alignY) {
	MaskPlan plan;
	const double sigmaPx = blurSigma(placement, width);
	blurRemap(placement, width, plan.scale, plan.offset);
	Rect rb;
	bool any = false;
	for (auto& r : regions) {
		if (isDegenerate(r)) continue;
		const Rect b = bounds(r);
		if (!any) {
			rb = b;
			any = true;
		} else {
			rb = { std::min(rb.l, b.l), std::min(rb.t, b.t), std::max(rb.r, b.r), std::max(rb.b, b.b) };
		}
	}
	if (!any) return plan;
	double cell = baseCell > 0 && std::isfinite(baseCell) ? baseCell : 1.0;
	while (sigmaPx / cell > kMaxMaskSigma) cell *= 2;
	for (int guard = 0; guard < 40; guard++) {
		const double margin = 50 * cell;
		const Rect area = rb.expanded(margin).intersect(objectBounds.expanded(margin));
		if (area.empty()) return plan;
		const double l = alignX + std::floor((area.l - alignX) / cell) * cell;
		const double t = alignY + std::floor((area.t - alignY) / cell) * cell;
		const double r = alignX + std::ceil((area.r - alignX) / cell) * cell;
		const double b = alignY + std::ceil((area.b - alignY) / cell) * cell;
		const double wd = std::round((r - l) / cell), hd = std::round((b - t) / cell);
		if (wd > kMaxMaskSide || hd > kMaxMaskSide) {
			cell *= 2;
			continue;
		}
		plan.empty = false;
		plan.left = l;
		plan.top = t;
		plan.cell = cell;
		plan.w = std::max(1, (int)wd);
		plan.h = std::max(1, (int)hd);
		plan.sigma = sigmaPx / cell;
		plan.radius = blurRadius(plan.sigma);
		uint64_t k = kFnvBasis;
		for (auto& reg : regions) {
			if (isDegenerate(reg)) continue;
			const uint32_t n = (uint32_t)reg.size();
			k = fnv1a(k, &n, sizeof(n));
			k = fnv1a(k, reg.data(), reg.size() * sizeof(Pt));
		}
		const double g[3] = { plan.left, plan.top, plan.cell };
		const int s[2] = { plan.w, plan.h };
		k = fnv1a(k, g, sizeof(g));
		k = fnv1a(k, s, sizeof(s));
		plan.key = k;
		return plan;
	}
	return plan;
}

double sampleMask(const std::vector<float>& mask, int w, int h, double qx, double qy) {
	const double fx = qx - 0.5, fy = qy - 0.5;
	const double x0 = std::floor(fx), y0 = std::floor(fy);
	const double tx = fx - x0, ty = fy - y0;
	auto at = [&](int x, int y) -> double {
		if (x < 0 || y < 0 || x >= w || y >= h) return 0;
		return mask[(size_t)y * w + x];
	};
	const int ix = (int)x0, iy = (int)y0;
	const double a = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * tx;
	const double b = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * tx;
	return a + (b - a) * ty;
}

}  // namespace ac
