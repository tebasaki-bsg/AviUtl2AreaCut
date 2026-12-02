// 領域切り抜き for AviUtl2 - 本体とのやり取り (保存データの分け方) のテスト
#include <cstdio>
#include <cstring>

#include "host.h"

using namespace ac;

int main() {
	int failed = 0;
	// 上限まで使ったデータを 16KB ずつに分け、つなぎ直して読めること (writeDoc と同じ分け方)
	Doc d;
	for (int k = 0; k < kMaxRegions; k++) {
		AreaRegion r;
		for (int i = 0; i < kMaxPoints; i++) r.points.push_back({ (float)i, (float)k });
		d.regions.push_back(r);
	}
	const auto blob = serialize(d);
	std::vector<std::pair<const void*, int>> chunks;
	for (int i = 0; i < kChunkCount; i++) {
		const size_t off = (size_t)i * kChunkSize;
		const int n = off < blob.size() ? (int)std::min<size_t>(kChunkSize, blob.size() - off) : 0;
		chunks.push_back({ n > 0 ? blob.data() + off : nullptr, n });
	}
	Doc e;
	if (!docFromChunks(chunks, e) || e != d) {
		std::printf("[NG] 分けたデータをつなぎ直して読めない\n");
		failed++;
	} else {
		std::printf("[ok] 分けたデータをつなぎ直して読める (%zu バイト、%d 項目)\n", blob.size(), (int)((blob.size() + kChunkSize - 1) / kChunkSize));
	}
	// 何も保存されていない (新しく付けたエフェクト) は false で、領域なし
	std::vector<std::pair<const void*, int>> empty(kChunkCount, { nullptr, 0 });
	Doc f;
	if (docFromChunks(empty, f)) {
		std::printf("[NG] 空のデータを読んだ\n");
		failed++;
	} else {
		std::printf("[ok] 空のデータは読まない\n");
	}
	return failed ? 1 : 0;
}
