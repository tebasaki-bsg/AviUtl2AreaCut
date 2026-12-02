// 領域切り抜き for AviUtl2 - 本体 (AviUtl2) とのやり取り (パペット変形 for AviUtl2 と同じ作り)
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "model.h"
#include "sdk.h"

namespace ac {

// エフェクト名・設定項目名 (エイリアスファイルのキー名にもなるので、公開後は変えない)
extern const wchar_t* const kEffectName;     // L"領域切り抜き"
extern const wchar_t* const kItemInvert;     // L"領域反転"
extern const wchar_t* const kItemPlacement;  // L"ぼかし方"
extern const wchar_t* const kItemWidth;      // L"ぼかしの幅"
extern const wchar_t* const kItemStrength;   // L"強さ"
extern const wchar_t* const kItemButton;     // L"設定ウィンドウを開く"
extern const wchar_t* const kDataNames[kChunkCount];
extern const wchar_t* const kLogPrefix;      // L"[領域切り抜き] "

// 本体から受け取ったハンドル
extern EDIT_HANDLE* g_edit;
extern LOG_HANDLE* g_logger;
extern HINSTANCE g_hinst;
extern std::atomic<int> g_editFrame;  // 現在の編集フレーム (シーン基準)

void logInfo(const std::wstring& s);
void logWarn(const std::wstring& s);
void logWarnOnce(const std::wstring& s);  // 同じ内容は1回だけ

// 編集対象の識別 (アプリ起動中は固有のID)
struct TargetRef {
	int64_t objectId = 0;
	int64_t effectId = 0;
};

// 編集セクション内で、IDからオブジェクトとエフェクトのハンドルを探す
bool findTarget(EDIT_SECTION* e, const TargetRef& t, int layerMax, OBJECT_HANDLE& obj, EFFECT_HANDLE& eff);

// エフェクトの汎用データ項目から読み込む / 書き込む
bool readDoc(EDIT_SECTION* e, EFFECT_HANDLE eff, Doc& doc);
bool writeDoc(EDIT_SECTION* e, EFFECT_HANDLE eff, const Doc& doc);
bool docFromChunks(const std::vector<std::pair<const void*, int>>& chunks, Doc& doc);

// ---- 専用ウィンドウへの入力画像の受け渡し ----
// フィルタ処理で、エフェクトに入ってきた画像 (自身の処理の前) を写し取ってウィンドウへ渡す
// グループ制御では配下のオブジェクトごとに画像と位置を受け取り、ウィンドウで重ねて表示する
struct CapturedImage {
	std::vector<PIXEL_RGBA> pixels;
	int w = 0, h = 0;
	Xform2D xf;     // 画像の座標 → 領域の座標 (自身のオブジェクトなら変換なし)
	int frame = 0;  // 写し取ったフレーム (シーン基準)
	int layer = 0;  // 描画対象のレイヤー (重ねる順)
};
struct CaptureSlot {
	std::mutex m;
	std::map<int64_t, CapturedImage> images;  // 描画対象のオブジェクトID → 画像
	int latestFrame = -1;
	uint64_t serial = 0;
	HWND notify = nullptr;                  // 画像が届いたら知らせるウィンドウ
	int64_t objectId = 0;                   // 編集対象のオブジェクト (グループ制御ではグループ制御のオブジェクト)
	std::atomic<int> requestedFrame{ -1 };  // このフレームの描画では必ず写し取る
};
void setCaptureSlot(int64_t effectId, std::shared_ptr<CaptureSlot> slot);  // nullptr で解除
std::shared_ptr<CaptureSlot> getCaptureSlot(int64_t effectId);
std::shared_ptr<CaptureSlot> getCaptureSlotByObject(int64_t objectId);

// ウィンドウメッセージ
constexpr UINT WM_AC_OPEN = WM_APP + 0x201;    // lParam = TargetRef* (メッセージ用ウィンドウ宛て)
constexpr UINT WM_AC_EVENT = WM_APP + 0x202;   // wParam = EVENT_TYPE (メッセージ用ウィンドウ宛て)
constexpr UINT WM_AC_RELOAD = WM_APP + 0x203;  // 編集ウィンドウ宛て : データを読み直す (wParam = 1 なら画像も)
constexpr UINT WM_AC_IMAGE = WM_APP + 0x204;   // 編集ウィンドウ宛て : 画像が届いた
constexpr UINT WM_AC_UNDO = WM_APP + 0x205;    // 編集ウィンドウ宛て : 操作を1つ取り消す (wParam = 1 ならやり直し)
extern HWND g_msgWnd;

// エフェクトが同じオブジェクト内で何番目の領域切り抜きか (1から)
int effectOrdinal(EDIT_SECTION* e, OBJECT_HANDLE obj, EFFECT_HANDLE eff);

}  // namespace ac
