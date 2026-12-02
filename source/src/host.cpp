// 領域切り抜き for AviUtl2 - 本体 (AviUtl2) とのやり取り
#include "host.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace ac {

const wchar_t* const kEffectName = L"領域切り抜き";
const wchar_t* const kItemInvert = L"領域反転";
const wchar_t* const kItemPlacement = L"ぼかし方";
const wchar_t* const kItemWidth = L"ぼかしの幅";
const wchar_t* const kItemStrength = L"強さ";
const wchar_t* const kItemButton = L"設定ウィンドウを開く";
const wchar_t* const kDataNames[kChunkCount] = { L"AreaData0", L"AreaData1", L"AreaData2", L"AreaData3",
												 L"AreaData4", L"AreaData5", L"AreaData6", L"AreaData7" };
const wchar_t* const kLogPrefix = L"[領域切り抜き] ";

EDIT_HANDLE* g_edit = nullptr;
LOG_HANDLE* g_logger = nullptr;
HINSTANCE g_hinst = nullptr;
std::atomic<int> g_editFrame{ -1 };
HWND g_msgWnd = nullptr;

static std::mutex g_captureMutex;
static std::map<int64_t, std::shared_ptr<CaptureSlot>> g_captures;

void setCaptureSlot(int64_t effectId, std::shared_ptr<CaptureSlot> slot) {
	std::lock_guard<std::mutex> lk(g_captureMutex);
	if (slot) {
		g_captures[effectId] = std::move(slot);
	} else {
		g_captures.erase(effectId);
	}
}

std::shared_ptr<CaptureSlot> getCaptureSlot(int64_t effectId) {
	std::lock_guard<std::mutex> lk(g_captureMutex);
	auto it = g_captures.find(effectId);
	return it == g_captures.end() ? nullptr : it->second;
}

std::shared_ptr<CaptureSlot> getCaptureSlotByObject(int64_t objectId) {
	std::lock_guard<std::mutex> lk(g_captureMutex);
	for (auto& kv : g_captures)
		if (kv.second && kv.second->objectId == objectId) return kv.second;
	return nullptr;
}

void logInfo(const std::wstring& s) {
	if (g_logger) g_logger->info(g_logger, (kLogPrefix + s).c_str());
}
void logWarn(const std::wstring& s) {
	if (g_logger) g_logger->warn(g_logger, (kLogPrefix + s).c_str());
}
void logWarnOnce(const std::wstring& s) {
	static std::mutex m;
	static std::set<std::wstring> done;
	{
		std::lock_guard<std::mutex> lk(m);
		if (!done.insert(s).second) return;
	}
	logWarn(s);
}

static bool matchEffect(EDIT_SECTION* e, OBJECT_HANDLE o, int64_t effectId, EFFECT_HANDLE& eff) {
	const int n = e->get_effect_list(o, nullptr, 0);
	if (n <= 0) return false;
	std::vector<EFFECT_HANDLE> list(n);
	const int got = e->get_effect_list(o, list.data(), n);
	for (int i = 0; i < got; i++) {
		if (e->get_effect_id(list[i]) == effectId) {
			eff = list[i];
			return true;
		}
	}
	return false;
}

bool findTarget(EDIT_SECTION* e, const TargetRef& t, int layerMax, OBJECT_HANDLE& obj, EFFECT_HANDLE& eff) {
	static int lastLayer = -1;
	auto scanLayer = [&](int layer) -> bool {
		int frame = 0;
		for (int guard = 0; guard < 100000; guard++) {
			OBJECT_HANDLE o = e->find_object(layer, frame);
			if (!o) return false;
			if (e->get_object_id(o) == t.objectId) {
				if (matchEffect(e, o, t.effectId, eff)) {
					obj = o;
					lastLayer = layer;
					return true;
				}
				return false;
			}
			const OBJECT_LAYER_FRAME lf = e->get_object_layer_frame(o);
			if (lf.end < frame) return false;
			frame = lf.end + 1;
		}
		return false;
	};
	if (lastLayer >= 0 && scanLayer(lastLayer)) return true;
	for (int layer = 0; layer <= std::max(layerMax, 0); layer++) {
		if (layer != lastLayer && scanLayer(layer)) return true;
	}
	return false;
}

bool docFromChunks(const std::vector<std::pair<const void*, int>>& chunks, Doc& doc) {
	std::vector<uint8_t> blob;
	for (auto& c : chunks) {
		if (c.first && c.second > 0) {
			const auto* p = (const uint8_t*)c.first;
			blob.insert(blob.end(), p, p + c.second);
		}
	}
	return deserialize(blob.data(), blob.size(), doc);
}

bool readDoc(EDIT_SECTION* e, EFFECT_HANDLE eff, Doc& doc) {
	std::vector<std::vector<uint8_t>> bufs(kChunkCount);
	std::vector<std::pair<const void*, int>> chunks;
	for (int i = 0; i < kChunkCount; i++) {
		const int size = e->get_effect_data_value(eff, kDataNames[i], nullptr, 0);
		if (size > 0) {
			bufs[i].resize(size);
			const int got = e->get_effect_data_value(eff, kDataNames[i], bufs[i].data(), size);
			chunks.push_back({ bufs[i].data(), got });
		}
	}
	return docFromChunks(chunks, doc);
}

bool writeDoc(EDIT_SECTION* e, EFFECT_HANDLE eff, const Doc& doc) {
	std::vector<uint8_t> blob = serialize(doc);
	if (blob.size() > kMaxBlob) return false;
	bool ok = true;
	uint8_t dummy = 0;
	for (int i = 0; i < kChunkCount; i++) {
		const size_t off = (size_t)i * kChunkSize;
		const int n = off < blob.size() ? (int)std::min<size_t>(kChunkSize, blob.size() - off) : 0;
		if (n > 0) {
			ok &= e->set_effect_data_value(eff, kDataNames[i], blob.data() + off, n);
		} else if (e->get_effect_data_value(eff, kDataNames[i], nullptr, 0) > 0) {
			e->set_effect_data_value(eff, kDataNames[i], &dummy, 0);
		}
	}
	return ok;
}

int effectOrdinal(EDIT_SECTION* e, OBJECT_HANDLE obj, EFFECT_HANDLE eff) {
	const int n = e->get_effect_list(obj, nullptr, 0);
	if (n <= 0) return 1;
	std::vector<EFFECT_HANDLE> list(n);
	const int got = e->get_effect_list(obj, list.data(), n);
	int ord = 0;
	for (int i = 0; i < got; i++) {
		LPCWSTR name = e->get_effect_name(list[i]);
		if (name && std::wcscmp(name, kEffectName) == 0) ord++;
		if (list[i] == eff) return std::max(ord, 1);
	}
	return 1;
}

}  // namespace ac
