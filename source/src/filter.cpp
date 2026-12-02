// 領域切り抜き for AviUtl2 - フィルタ効果
#include <d3dcommon.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "host.h"
#include "model.h"
#include "shaders.h"

namespace ac {

namespace {

bool procVideo(FILTER_PROC_VIDEO* video);
void* createState(int64_t effectId);
void destroyState(int64_t effectId, void* userdata);
void onOpenButton(EDIT_SECTION* edit, OBJECT_HANDLE object, LPCWSTR effect, LPCWSTR item);

// ---- 設定項目 ----
FILTER_ITEM_CHECK g_itemInvert(kItemInvert, false);
FILTER_ITEM_SELECT::ITEM g_placementList[] = { { L"内側", 0 }, { L"外側", 1 }, { L"両側", 2 }, { nullptr, 0 } };
FILTER_ITEM_SELECT g_itemPlacement(kItemPlacement, 2, g_placementList);
FILTER_ITEM_TRACK g_itemWidth(kItemWidth, 0.0, 0.0, 500.0, 0.1);
FILTER_ITEM_TRACK g_itemStrength(kItemStrength, 100.0, 0.0, 100.0, 0.1);
FILTER_ITEM_BUTTON g_itemButton(kItemButton, onOpenButton);
FILTER_ITEM_DATA<void> g_data0(kDataNames[0]);
FILTER_ITEM_DATA<void> g_data1(kDataNames[1]);
FILTER_ITEM_DATA<void> g_data2(kDataNames[2]);
FILTER_ITEM_DATA<void> g_data3(kDataNames[3]);
FILTER_ITEM_DATA<void> g_data4(kDataNames[4]);
FILTER_ITEM_DATA<void> g_data5(kDataNames[5]);
FILTER_ITEM_DATA<void> g_data6(kDataNames[6]);
FILTER_ITEM_DATA<void> g_data7(kDataNames[7]);
FILTER_ITEM_DATA<void>* const g_dataItems[kChunkCount] = { &g_data0, &g_data1, &g_data2, &g_data3, &g_data4, &g_data5, &g_data6, &g_data7 };

void* g_items[] = { &g_itemInvert, &g_itemPlacement, &g_itemWidth, &g_itemStrength, &g_itemButton, &g_data0, &g_data1, &g_data2,
					&g_data3,	   &g_data4,		 &g_data5,	  &g_data6,		  &g_data7,		nullptr };

FILTER_PLUGIN_TABLE g_table = {
	FILTER_PLUGIN_TABLE::FLAG_VIDEO | FILTER_PLUGIN_TABLE::FLAG_USERDATA,
	kEffectName,
	L"加工",
	L"領域切り抜き for AviUtl2 v0.1.0",
	g_items,
	procVideo,
	nullptr,
	createState,
	destroyState,
};

// ---- シェーダー (最初に使うときに d3dcompiler_47.dll でコンパイルする) ----
struct Shaders {
	std::mutex m;
	bool tried = false, ok = false;
	std::vector<uint8_t> blur, apply;
};
Shaders g_shaders;

typedef HRESULT(WINAPI* PFN_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**,
										 ID3DBlob**);

bool compileOne(PFN_D3DCompile fn, const char* src, const char* name, std::vector<uint8_t>& out) {
	for (const char* p = src; *p; p++) {
		if ((unsigned char)*p >= 0x80) {
			logWarn(L"シェーダーのソースに ASCII 以外の文字があります");
			return false;
		}
	}
	ID3DBlob* code = nullptr;
	ID3DBlob* err = nullptr;
	const UINT kOptimization3 = 1u << 15;  // D3DCOMPILE_OPTIMIZATION_LEVEL3
	const HRESULT hr = fn(src, std::strlen(src), name, nullptr, nullptr, "psmain", "ps_5_0", kOptimization3, 0, &code, &err);
	if (FAILED(hr) || !code) {
		std::wstring msg = L"シェーダーのコンパイルに失敗しました (" + std::wstring(name, name + std::strlen(name)) + L")";
		if (err) {
			const char* e = (const char*)err->GetBufferPointer();
			const size_t n = err->GetBufferSize();
			std::wstring w;
			for (size_t i = 0; i < n && e[i]; i++) w += (wchar_t)(unsigned char)e[i];
			msg += L" : " + w;
		}
		logWarn(msg);
		if (code) code->Release();
		if (err) err->Release();
		return false;
	}
	const auto* b = (const uint8_t*)code->GetBufferPointer();
	out.assign(b, b + code->GetBufferSize());
	code->Release();
	if (err) err->Release();
	return true;
}

bool ensureShaders() {
	std::lock_guard<std::mutex> lk(g_shaders.m);
	if (g_shaders.tried) return g_shaders.ok;
	g_shaders.tried = true;
	HMODULE dll = LoadLibraryW(L"d3dcompiler_47.dll");
	if (!dll) {
		logWarn(L"d3dcompiler_47.dll を読み込めませんでした。何もせずに素通しします");
		return false;
	}
	auto fn = (PFN_D3DCompile)(void*)GetProcAddress(dll, "D3DCompile");
	if (!fn) {
		logWarn(L"D3DCompile が見つかりませんでした。何もせずに素通しします");
		return false;
	}
	g_shaders.ok = compileOne(fn, kBlurShader, "areacut_blur", g_shaders.blur) && compileOne(fn, kApplyShader, "areacut_apply", g_shaders.apply);
	return g_shaders.ok;
}

// ---- エフェクトごとの状態 ----
std::atomic<uint64_t> g_stateSerial{ 0 };

struct EffectState {
	std::mutex m;
	// 状態ごとに固有の番号。キャッシュバッファの名前に入れ、ほかの状態 (プレビューと画像の取得など) と同じ名前を使わない
	const uint64_t uid = ++g_stateSerial;
	uint64_t dataHash = 0;
	bool dataParsed = false;
	Doc doc;
	std::vector<Ring> rings;
	// 塗ったマスク (CPU 側に取っておき、毎回その回だけの画像リソースに送る)。描画対象のオブジェクトごと
	struct Coverage {
		uint64_t key = 0;
		std::vector<PIXEL_RGBA> pixels;
		int lastFrame = 0;
	};
	std::map<int64_t, Coverage> coverage;
};

void* createState(int64_t) { return new EffectState(); }
void destroyState(int64_t, void* userdata) { delete static_cast<EffectState*>(userdata); }

// 「設定ウィンドウを開く」ボタン
void onOpenButton(EDIT_SECTION* edit, OBJECT_HANDLE object, LPCWSTR effect, LPCWSTR) {
	if (!edit || !object) return;
	EFFECT_HANDLE eff = edit->find_effect(object, effect);
	if (!eff) {
		logWarn(L"ボタンの対象エフェクトが見つかりません");
		return;
	}
	auto* ref = new TargetRef{ edit->get_object_id(object), edit->get_effect_id(eff) };
	if (!g_msgWnd || !PostMessageW(g_msgWnd, WM_AC_OPEN, 0, (LPARAM)ref)) delete ref;
}

bool objectHasEffect(EDIT_SECTION* e, OBJECT_HANDLE obj, EFFECT_HANDLE eff) {
	const int n = e->get_effect_list(obj, nullptr, 0);
	if (n <= 0) return false;
	std::vector<EFFECT_HANDLE> list(n);
	const int got = e->get_effect_list(obj, list.data(), n);
	for (int i = 0; i < got; i++) {
		if (list[i] == eff || (e->get_effect_id(list[i]) != 0 && e->get_effect_id(list[i]) == e->get_effect_id(eff))) return true;
	}
	return false;
}

// 領域切り抜きが付いているオブジェクトを探す (グループ制御に付けた場合はグループ制御のオブジェクト)
OBJECT_HANDLE findOwner(FILTER_PROC_VIDEO* video) {
	OBJECT_HANDLE owner = video->object->handle;
	if (!video->edit || !owner || !video->object->effect_handle) return owner;
	if (objectHasEffect(video->edit, owner, video->object->effect_handle)) return owner;
	for (int i = 0; i < 16; i++) {
		OBJECT_HANDLE g = video->get_group_control_object(i);
		if (!g) break;
		if (objectHasEffect(video->edit, g, video->object->effect_handle)) return g;
	}
	return owner;
}

// その回だけの画像リソースの名前 (フィルタ処理の最後に解放する)
std::wstring resName(const wchar_t* kind, uint64_t uid, int64_t objectId) {
	return std::wstring(kind) + std::to_wstring(uid) + L"_" + std::to_wstring(objectId);
}

bool procVideo(FILTER_PROC_VIDEO* video) {
	const int w = video->object->width, h = video->object->height;
	if (w <= 0 || h <= 0) return true;

	static EffectState fallback;
	EffectState* st = video->userdata ? static_cast<EffectState*>(video->userdata) : &fallback;
	std::lock_guard<std::mutex> lk(st->m);

	// ---- 保存データ (変わったときだけ読み直す) ----
	{
		uint64_t hsh = kFnvBasis;
		for (auto* item : g_dataItems) {
			const int n = item->value ? item->size : 0;
			hsh = fnv1a(hsh, &n, sizeof(n));
			if (n > 0) hsh = fnv1a(hsh, item->value, (size_t)n);
		}
		if (!st->dataParsed || hsh != st->dataHash) {
			std::vector<std::pair<const void*, int>> chunks;
			for (auto* item : g_dataItems) chunks.push_back({ item->value, item->size });
			Doc d;
			if (!docFromChunks(chunks, d)) d = Doc{};
			st->doc = std::move(d);
			st->rings = st->doc.activeRings();
			st->dataHash = hsh;
			st->dataParsed = true;
		}
	}

	// ---- グループ制御かどうか ----
	// グループ制御に付けた場合、このフィルタは配下のオブジェクトごとに呼ばれる。
	// 領域はグループの座標で持ち、各オブジェクトの位置・回転・拡大率から、画像の画素をグループの座標へ写して切る
	const OBJECT_HANDLE owner = findOwner(video);
	const bool group = (owner && owner != video->object->handle) || video->object->layer != video->object->effect_layer;
	Xform2D xf;
	if (group) {
		OBJECT_IMAGE_PARAM op{};
		op.sx = op.sy = op.sz = 1;
		if (video->get_output_image_param(nullptr, 0, &op, sizeof(op))) {
			xf.x = op.x;
			xf.y = op.y;
			xf.cx = op.cx;
			xf.cy = op.cy;
			xf.rz = op.rz;
			xf.sx = op.sx;
			xf.sy = op.sy;
		}
	}
	const int sceneFrame = video->object->frame_s + video->object->frame;

	// ---- 専用ウィンドウへ入力画像を渡す ----
	// 写し先の大きさを渡す get_image_resource_data を使う (大きさが合わなければ失敗するだけで、はみ出して書かない)
	auto slot = getCaptureSlot(video->object->effect_id);
	if (!slot && video->edit && owner) slot = getCaptureSlotByObject(video->edit->get_object_id(owner));
	const bool capture = slot && (sceneFrame == slot->requestedFrame.load() || sceneFrame == g_editFrame.load());
	if (capture) {
		int tw = 0, th = 0;
		const bool hasSize = video->get_image_resource_size(L"object", &tw, &th);
		if (hasSize && tw > 0 && th > 0 && tw <= 16384 && th <= 16384) {
			std::vector<PIXEL_RGBA> px((size_t)tw * th);
			const bool got = video->get_image_resource_data(L"object", px.data(), tw, th, tw * (int)sizeof(PIXEL_RGBA), OUTPUT_PIXEL_FORMAT::RGBA);
			if (got) {
				{
					std::lock_guard<std::mutex> lk2(slot->m);
					if (slot->latestFrame != sceneFrame) {
						slot->images.clear();  // 別のフレームの画像は捨てる
						slot->latestFrame = sceneFrame;
					}
					CapturedImage& ci = slot->images[video->object->id];
					ci.pixels = std::move(px);
					ci.w = tw;
					ci.h = th;
					ci.xf = xf;
					ci.frame = sceneFrame;
					ci.layer = video->object->layer;
					slot->serial++;
				}
				if (slot->notify) PostMessageW(slot->notify, WM_AC_IMAGE, 0, 0);
			}
		}
	}

	// ---- 何もしないとき ----
	const double strength = std::clamp(g_itemStrength.value / 100.0, 0.0, 1.0);
	if (st->rings.empty() || !(strength > 0)) return true;
	if (!ensureShaders()) return true;

	const BlurPlacement placement = (BlurPlacement)std::clamp(g_itemPlacement.value, 0, 2);
	const double width = std::max(0.0, g_itemWidth.value);
	const bool invert = g_itemInvert.value;

	// ---- マスクの範囲と解像度 ----
	const double baseCell = group ? baseCellForScale(std::min(std::fabs(xf.sx), std::fabs(xf.sy))) : 1.0;
	const Rect objBounds = xf.imageBounds(w, h);
	const double alignX = group ? 0.0 : -w / 2.0, alignY = group ? 0.0 : -h / 2.0;
	const MaskPlan plan = planMask(st->rings, objBounds, placement, width, baseCell, alignX, alignY);

	ApplyParams ap{};
	ap.shape[0] = (float)plan.scale;
	ap.shape[1] = (float)plan.offset;
	ap.shape[2] = (float)strength;
	ap.shape[3] = invert ? 1.0f : 0.0f;
	ap.hasMask = 0;

	// 古い記録を捨てる (100 フレーム以上使っていないオブジェクト)
	for (auto it = st->coverage.begin(); it != st->coverage.end();) {
		if (std::abs(sceneFrame - it->second.lastFrame) > 100 && it->first != video->object->id) {
			it = st->coverage.erase(it);
		} else {
			++it;
		}
	}

	const int64_t oid = video->object->id;
	const std::wstring covName = resName(L"resource:areacut_cov_", st->uid, oid);
	const std::wstring tmpName = resName(L"resource:areacut_tmp_", st->uid, oid);
	const std::wstring blurName = resName(L"resource:areacut_blur_", st->uid, oid);
	bool createdCov = false, createdBlur = false;
	auto releaseAll = [&]() {
		if (createdCov) video->release_image_resource(covName.c_str());
		if (createdBlur) {
			video->release_image_resource(tmpName.c_str());
			video->release_image_resource(blurName.c_str());
		}
	};
	std::wstring maskName;
	if (!plan.empty) {
		// 塗り (CPU)。領域・範囲・解像度が変わったときだけ塗り直す
		auto& cv = st->coverage[oid];
		cv.lastFrame = sceneFrame;
		if (cv.key != plan.key || cv.pixels.size() != (size_t)plan.w * plan.h) {
			const std::vector<float> cov = coverage(st->rings, plan.left, plan.top, plan.w, plan.h, plan.cell);
			cv.pixels.resize(cov.size());
			for (size_t i = 0; i < cov.size(); i++) {
				const unsigned char v = (unsigned char)std::lround(std::clamp(cov[i], 0.0f, 1.0f) * 255.0f);
				cv.pixels[i] = PIXEL_RGBA{ v, v, v, 255 };
			}
			cv.key = plan.key;
		}
		// その回だけの画像リソースへ送る
		createdCov = video->set_image_resource_data(covName.c_str(), cv.pixels.data(), plan.w, plan.h, plan.w * (int)sizeof(PIXEL_RGBA),
													 INPUT_PIXEL_FORMAT::RGBA);
		if (!createdCov) {
			logWarnOnce(L"マスクの画像を作れませんでした");
			return true;
		}
		const bool blurred = plan.sigma > 0;
		if (blurred) {
			// ぼかし (GPU、横 → 縦)
			std::vector<PIXEL_RGBA> zero((size_t)plan.w * plan.h, PIXEL_RGBA{ 0, 0, 0, 0 });
			createdBlur = true;
			bool ok = video->set_image_resource_data(tmpName.c_str(), zero.data(), plan.w, plan.h, plan.w * (int)sizeof(PIXEL_RGBA), INPUT_PIXEL_FORMAT::RGBA) &&
					  video->set_image_resource_data(blurName.c_str(), zero.data(), plan.w, plan.h, plan.w * (int)sizeof(PIXEL_RGBA), INPUT_PIXEL_FORMAT::RGBA);
			BlurParams bp{ plan.radius, (float)plan.sigma, 1, 0, plan.w, plan.h, 0, 0 };
			LPCWSTR src1[] = { covName.c_str() };
			ok = ok && video->exec_pixelshader_data(g_shaders.blur.data(), (int)g_shaders.blur.size(), tmpName.c_str(), src1, 1, &bp, sizeof(bp), nullptr,
													 nullptr);
			bp.dirX = 0;
			bp.dirY = 1;
			LPCWSTR src2[] = { tmpName.c_str() };
			ok = ok && video->exec_pixelshader_data(g_shaders.blur.data(), (int)g_shaders.blur.size(), blurName.c_str(), src2, 1, &bp, sizeof(bp), nullptr,
													 nullptr);
			if (!ok) {
				logWarnOnce(L"ぼかしのシェーダーを実行できませんでした");
				releaseAll();
				return true;
			}
		}
		maskName = blurred ? blurName : covName;

		// 画像の画素の中心 (SV_Position) → マスクの画素の座標
		//   q = ( (x, y) + M · (pos − (w/2, h/2) − (cx, cy)) − (left, top) ) / cell   M = R(rz)·S(sx, sy)
		const double rad = xf.rz * 3.14159265358979323846 / 180.0;
		const double c = std::cos(rad), s = std::sin(rad);
		const double m00 = c * xf.sx, m01 = -s * xf.sy, m10 = s * xf.sx, m11 = c * xf.sy;
		const double ox = -w / 2.0 - xf.cx, oy = -h / 2.0 - xf.cy;
		const double inv = 1.0 / plan.cell;
		ap.rowX[0] = (float)(m00 * inv);
		ap.rowX[1] = (float)(m01 * inv);
		ap.rowX[2] = (float)((m00 * ox + m01 * oy + xf.x - plan.left) * inv);
		ap.rowY[0] = (float)(m10 * inv);
		ap.rowY[1] = (float)(m11 * inv);
		ap.rowY[2] = (float)((m10 * ox + m11 * oy + xf.y - plan.top) * inv);
		ap.maskW = plan.w;
		ap.maskH = plan.h;
		ap.hasMask = 1;
	}

	// ---- 消す (α だけに掛ける) ----
	LPCWSTR res[] = { maskName.c_str() };
	const bool ok = video->exec_pixelshader_data(g_shaders.apply.data(), (int)g_shaders.apply.size(), L"object", ap.hasMask ? res : nullptr,
												 ap.hasMask ? 1 : 0, &ap, sizeof(ap), video->get_blend_state(BLEND_STATE_MODE::MASK), nullptr);
	if (!ok) logWarnOnce(L"消すシェーダーを実行できませんでした");
	releaseAll();
	return true;
}

}  // namespace

FILTER_PLUGIN_TABLE* filterTable() { return &g_table; }

}  // namespace ac
