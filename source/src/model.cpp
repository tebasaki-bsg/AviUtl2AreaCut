// 領域切り抜き for AviUtl2 - データと保存の形
#include "model.h"

#include <cmath>
#include <cstring>

namespace ac {

namespace {
constexpr uint8_t kMagic[4] = { 'A', 'C', 'U', 'T' };
constexpr uint16_t kVersion = 1;

template <class T>
void put(std::vector<uint8_t>& b, T v) {
	const size_t o = b.size();
	b.resize(o + sizeof(T));
	std::memcpy(b.data() + o, &v, sizeof(T));
}

struct Reader {
	const uint8_t* p;
	size_t n, pos = 0;
	template <class T>
	bool get(T& v) {
		if (pos + sizeof(T) > n) return false;
		std::memcpy(&v, p + pos, sizeof(T));
		pos += sizeof(T);
		return true;
	}
};
}  // namespace

Ring AreaRegion::toRing() const {
	Ring r;
	r.reserve(points.size());
	for (auto& p : points) r.push_back({ p.x, p.y });
	return r;
}

void Doc::normalize() {
	std::vector<AreaRegion> out;
	for (auto& r : regions) {
		if ((int)out.size() >= kMaxRegions) break;
		if ((int)r.points.size() < kMinPoints) continue;
		AreaRegion c = r;
		if ((int)c.points.size() > kMaxPoints) c.points.resize(kMaxPoints);
		for (auto& p : c.points) {
			if (!std::isfinite(p.x)) p.x = 0;
			if (!std::isfinite(p.y)) p.y = 0;
		}
		out.push_back(std::move(c));
	}
	regions = std::move(out);
}

std::vector<Ring> Doc::activeRings() const {
	std::vector<Ring> v;
	for (auto& r : regions) {
		if (!r.enabled) continue;
		Ring ring = r.toRing();
		if (!isDegenerate(ring)) v.push_back(std::move(ring));
	}
	return v;
}

bool Doc::operator==(const Doc& o) const {
	if (regions.size() != o.regions.size()) return false;
	for (size_t i = 0; i < regions.size(); i++) {
		const auto& a = regions[i];
		const auto& b = o.regions[i];
		if (a.enabled != b.enabled || a.points.size() != b.points.size()) return false;
		for (size_t k = 0; k < a.points.size(); k++)
			if (a.points[k].x != b.points[k].x || a.points[k].y != b.points[k].y) return false;
	}
	return true;
}

std::vector<uint8_t> serialize(const Doc& doc) {
	std::vector<uint8_t> b;
	b.insert(b.end(), kMagic, kMagic + 4);
	put<uint16_t>(b, kVersion);
	put<uint16_t>(b, (uint16_t)doc.regions.size());
	for (auto& r : doc.regions) {
		put<uint8_t>(b, r.enabled ? 1 : 0);
		put<uint8_t>(b, 0);
		put<uint16_t>(b, (uint16_t)r.points.size());
		for (auto& p : r.points) {
			put<float>(b, p.x);
			put<float>(b, p.y);
		}
	}
	return b;
}

bool deserialize(const uint8_t* data, size_t size, Doc& out) {
	if (!data || size < 8 || std::memcmp(data, kMagic, 4) != 0) return false;
	Reader rd{ data, size, 4 };
	uint16_t ver = 0, count = 0;
	if (!rd.get(ver) || !rd.get(count) || ver < 1) return false;
	Doc d;
	for (int i = 0; i < count; i++) {
		uint8_t flags = 0, reserved = 0;
		uint16_t n = 0;
		if (!rd.get(flags) || !rd.get(reserved) || !rd.get(n)) return false;
		AreaRegion r;
		r.enabled = (flags & 1) != 0;
		r.points.resize(n);
		for (auto& p : r.points)
			if (!rd.get(p.x) || !rd.get(p.y)) return false;
		d.regions.push_back(std::move(r));
	}
	d.normalize();
	out = std::move(d);
	return true;
}

}  // namespace ac
