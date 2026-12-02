// 領域切り抜き for AviUtl2 - データと保存の形
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core.h"

namespace ac {

constexpr int kChunkCount = 8;     // 汎用データ項目の数
constexpr int kChunkSize = 16384;  // 1項目あたりの最大サイズ (16KB)
constexpr size_t kMaxBlob = (size_t)kChunkCount * kChunkSize;

struct AreaPoint {
	float x = 0, y = 0;  // 画像の中心が原点の px (グループ制御ではグループ制御の位置が原点)
};

struct AreaRegion {
	bool enabled = true;
	std::vector<AreaPoint> points;  // 3〜256 点。最後の点から最初の点へ戻る閉じた折れ線
	Ring toRing() const;
};

struct Doc {
	std::vector<AreaRegion> regions;  // 32 個まで
	// 上限を超えた分・点が 3 つ未満の領域を取り除く
	void normalize();
	// 描画に使う領域 (有効で、面積が 0 でないもの)
	std::vector<Ring> activeRings() const;
	bool operator==(const Doc& o) const;
	bool operator!=(const Doc& o) const { return !(*this == o); }
};

// 保存の形 (リトルエンディアン)
//   "ACUT" / uint16 版(1) / uint16 領域の数 / 領域ごとに { uint8 フラグ(bit0 = 有効) / uint8 予備 / uint16 点の数 / float X,Y × 点の数 }
// データが空・壊れているときは false
bool deserialize(const uint8_t* data, size_t size, Doc& out);
std::vector<uint8_t> serialize(const Doc& doc);

}  // namespace ac
