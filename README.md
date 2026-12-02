# 領域切り抜き for AviUtl2

v0.1.0（試作4）

点をつないだ閉じた折れ線（領域）で画像の一部を透明にして消す、AviUtl ExEdit2 用のプラグインです。「領域反転」をオンにすると、囲んだ部分だけを残して外側を消します。
YMM4 用プラグイン「領域切り抜き（YMM4AreaCut）」を AviUtl2 向けに作り直したものです。

配布場所：[GitHub の Releases](https://github.com/tebasaki-bsg/AviUtl2AreaCut/releases)

## 注意事項

領域切り抜き for AviUtl2 は、AviUtl ExEdit2 の作者（ＫＥＮくん）とは関係のない非公式のプラグインです。  
このプラグインについて、AviUtl ExEdit2 の作者へ問い合わせないでください。

領域切り抜き for AviUtl2 は無保証で提供されます。  
領域切り抜き for AviUtl2 を使用したこと及び使用しなかったことによるいかなる損害について、開発者は責任を負いません。

これに同意できない場合、あなたは領域切り抜き for AviUtl2 を使用することができません。

## 動作環境

- Windows 10 / 11（64bit）
- AviUtl ExEdit2（2026/11/28 版の SDK で作成）
- 動作確認：AviUtl ExEdit2 v2.1.20

## 導入

1. [Releases](https://github.com/tebasaki-bsg/AviUtl2AreaCut/releases) から `AreaCut.aux2` を入手します。
2. `AreaCut.aux2` を `C:\ProgramData\aviutl2\Plugin\` に置きます（一つ下のフォルダでも可）。
3. AviUtl2 を起動し直します。
4. オブジェクトに「フィルタ効果を追加」→「加工」→「領域切り抜き」を追加します。

更新するときは、AviUtl2 を終了してから `AreaCut.aux2` を上書きします。

## アンインストール

AviUtl2 を終了し、`AreaCut.aux2` を削除します。  
このプラグインは設定ファイルやログなどのファイルを作りません。領域のデータは AviUtl2 のプロジェクトの中に保存されます。

## 不具合の報告・連絡先

X：[@TebaTech_bsg](https://x.com/TebaTech_bsg)  
不具合のときは、AviUtl2 のログのうち「[領域切り抜き]」を含む行を添えていただけると助かります。

## 設定画面の項目

| 項目 | 初期値 | 内容 |
|---|---|---|
| 領域反転 | オフ | オフ：囲んだ部分を消す／オン：囲んだ部分だけを残し、外側を消す。専用ウィンドウでも切り替えられます（同じ値） |
| ぼかし方 | 両側 | ふちをぼかす帯を、線の内側・外側・両側（内と外に半分ずつ）のどこに付けるか |
| ぼかしの幅 | 0 px | ふちをぼかす幅（0〜500px）。0 はくっきり切ります。移動方法で動かせます |
| 強さ | 100% | 消す強さ。100% で完全に透明、50% なら半分の濃さになります。移動方法で動かせます |
| 設定ウィンドウを開く | ― | 領域を編集する専用ウィンドウを開きます。エフェクトごとに別のウィンドウが開きます |

- 追加した直後のエフェクトには、領域がありません（何も消えません）。
- 領域は 1 つのエフェクトに 32 個まで、1 つの領域に 3〜256 点まで置けます。重なった領域は、まとめて1つの形として扱います（自分と交差した領域は、ぐるっと回った部分も内側）。
- 点の座標は、画像の中心を原点にした px です（0.1px 単位）。画像の外にも置けます。点の位置は中間点では動きません。
- 図形の「サイズ」などで画像の大きさを変えても、領域は元の位置（px）のままです（拡大率には合わせて大きさが変わります）。

## 専用ウィンドウ

画像は、この領域切り抜きに入ってくる画像（上のフィルタ効果の適用後、自身の処理の前）です。消える部分を赤の半透明で表示します（ぼかしは表示しません）。

| 操作 | 内容 |
|---|---|
| 右上の「＋」 | 領域を描き始めます（もう一度押すとやめます）。画像の上をクリックして点を置き、最初の点をクリックするかダブルクリックすると閉じて領域になります（3 点から。256 点目を置くと自動で閉じます） |
| 描いている途中の右クリック・Esc | 描くのをやめます |
| 点を左クリック／ドラッグ | 選択／位置を変更 |
| 線を左クリック（最後の点から最初の点へ戻る線も） | その位置に点を増やして選択（そのままドラッグ可） |
| 点を右クリック | その点を消します（点が 3 つの領域では何もしません） |
| 右上の「－」 | 選んだ点を消します（点が 3 つの領域では領域ごと消します） |
| 右上の十字のボタン | 表示を初期化 |
| 右上の円形の矢印 | 画像を読み直す（再生位置を動かしたときは自動で読み直します） |
| Ctrl＋ホイール | 拡大縮小（画像全体が入る大きさの 64 倍まで） |
| 中ボタンドラッグ・スクロールバー・ホイール | 表示位置の移動（拡大したときは、画像の端をキャンバスの真ん中まで動かせます） |
| Esc | 選択を外す |
| Ctrl＋Z／Ctrl＋Y（ウィンドウが前面のとき） | 操作を1つずつ取り消す・やり直す（最大100回）。AviUtl2 本体の「元に戻す」「やり直し」には渡しません。本体側で変更があった場合、記録は破棄されます |

- 下の欄の一番上には、いつも「領域反転」が出ます（設定画面の「領域反転」と同じ値で、どちらで変えても同じです。Ctrl＋Z でも戻せます）。その下に、選んだ点の領域の「有効」と、その点の X・Y が出ます。無効にした領域は半透明で表示され、消す処理には使われません。
- 数値の欄は、横にドラッグで変更（Shift で細かく、Ctrl で大きく）、クリックで直接入力、−／＋ で 1px ずつ変更できます。
- ドラッグや数値の変更は、マウスを離したときに本体へ保存されます（1回の操作が本体の1回の「元に戻す」になります）。

## グループ制御で使う

グループ制御に「領域切り抜き」を追加すると、配下のオブジェクト全体を1枚の絵として切り抜きます。

- 領域の座標は、グループ制御の座標（グループ制御の位置が原点）になります。
- 配下の各オブジェクトの X・Y・中心X/Y・Z軸回転・拡大率から、グループの中での位置を求めて切ります。ぼかしもグループの座標でかけるので、オブジェクトどうしの境目で切り口がずれません。
- 専用ウィンドウには、配下のオブジェクトをすべて重ねて表示します。
- X軸・Y軸回転（3D の傾き）は考慮しません。

## 制限事項

- AviUtl2 のプレビュー画面の上には領域を表示せず、そこでは編集もできません（編集は専用ウィンドウで行います）。
- フィルタオブジェクトとしては使えません。
- 個別オブジェクト（文字毎に個別オブジェクトなど）では、それぞれの画像の中心を原点にして切ります。
- 出力の画像の大きさは、入力と同じです（ぼかしで画像の外に広がることはありません）。
- 処理には Windows の `d3dcompiler_47.dll`（Windows 10 / 11 に標準で入っています）を使います。読み込めない場合は何もせずに素通しし、ログに書きます。

## 変更履歴

v0.1.0  
最初の版（公開前の試作。試作2〜3 で、拡大率や図形のサイズを変えた後に AviUtl2 が落ちる不具合を直し、「領域反転」を専用ウィンドウにも置いた）

## 技術情報

- 消す量：領域を1つずつ Winding の規則で塗って和をとったマスク m を作り、ぼかし方ごとに 内側：clamp(2·blur(m, w/2) − 1)、外側：clamp(2·blur(m, w/2))、両側：blur(m, w/4) とします（w はぼかしの幅、blur はガウスのぼかしで σ に当たる値）。強さ s のとき、消す量は s·m̃（領域反転では s·(1 − m̃)）で、不透明度に 1 − 消す量 を掛けます。YMM4 版と同じ式です。
- マスクの塗りは CPU（1 画素を 4×4 に分けたアンチエイリアス）で、領域が変わったときだけ塗り直してキャッシュバッファに置きます。ぼかしと消す処理は AviUtl2 の `exec_pixelshader_data()` でピクセルシェーダーを実行します（GPU）。ぼかしの幅が大きいときは、マスクの解像度を 1/2、1/4… に下げてぼかします。
- データ：設定画面に表示されない汎用データ項目（AreaData0〜7）に保存
- AviUtl2 SDK：ＫＥＮくん作（ソースの `source/sdk/` に同梱。ライセンスは下記 Credits を参照）

## ライセンス

領域切り抜き for AviUtl2 は MIT License で公開しています。詳しくは [LICENSE](LICENSE) を参照してください。  
同梱・使用している他のソフトウェアのライセンスは、下記 Credits を参照してください。

## Credits

領域切り抜き for AviUtl2 は、以下のソフトウェアを使用・参考にして作られています。

### [AviUtl ExEdit2 Plugin SDK](https://spring-fragrance.mints.ne.jp/aviutl/)

> [!NOTE]
> SDK のヘッダーファイルを未改変のまま `source/sdk/` に同梱し、ビルドに使用しています。

<details>
<summary>The MIT License</summary>

```
The MIT License

Copyright (c) 2025 Kenkun

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
</details>

### [Mingw-w64](https://github.com/mingw-w64/mingw-w64)

> [!NOTE]
> プラグイン本体（`AreaCut.aux2`）は、ビルド時に MinGW-w64 のランタイムの一部が静的にリンクされています。

<details>
<summary>MinGW-w64 runtime licensing</summary>

```
MinGW-w64 runtime licensing
***************************

This program or library was built using MinGW-w64 and statically
linked against the MinGW-w64 runtime. Some parts of the runtime
are under licenses which require that the copyright and license
notices are included when distributing the code in binary form.
These notices are listed below.


========================
Overall copyright notice
========================

Copyright (c) 2009, 2010, 2011, 2012, 2013 by the mingw-w64 project

This license has been certified as open source. It has also been designated
as GPL compatible by the Free Software Foundation (FSF).

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

   1. Redistributions in source code must retain the accompanying copyright
      notice, this list of conditions, and the following disclaimer.
   2. Redistributions in binary form must reproduce the accompanying
      copyright notice, this list of conditions, and the following disclaimer
      in the documentation and/or other materials provided with the
      distribution.
   3. Names of the copyright holders must not be used to endorse or promote
      products derived from this software without prior written permission
      from the copyright holders.
   4. The right to distribute this software or to use it for any purpose does
      not give you the right to use Servicemarks (sm) or Trademarks (tm) of
      the copyright holders.  Use of them is covered by separate agreement
      with the copyright holders.
   5. If any files are modified, you must cause the modified files to carry
      prominent notices stating that you changed the files and the date of
      any change.

Disclaimer

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY EXPRESSED
OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO
EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA,
OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

========================================
getopt, getopt_long, and getop_long_only
========================================

Copyright (c) 2002 Todd C. Miller <Todd.Miller@courtesan.com>

Permission to use, copy, modify, and distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

Sponsored in part by the Defense Advanced Research Projects
Agency (DARPA) and Air Force Research Laboratory, Air Force
Materiel Command, USAF, under agreement number F39502-99-1-0512.

        *       *       *       *       *       *       *

Copyright (c) 2000 The NetBSD Foundation, Inc.
All rights reserved.

This code is derived from software contributed to The NetBSD Foundation
by Dieter Baron and Thomas Klausner.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
 1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.
 2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS
BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.


===============================================================
gdtoa: Converting between IEEE floating point numbers and ASCII
===============================================================

The author of this software is David M. Gay.

Copyright (C) 1997, 1998, 1999, 2000, 2001 by Lucent Technologies
All Rights Reserved

Permission to use, copy, modify, and distribute this software and
its documentation for any purpose and without fee is hereby
granted, provided that the above copyright notice appear in all
copies and that both that the copyright notice and this
permission notice and warranty disclaimer appear in supporting
documentation, and that the name of Lucent or any of its entities
not be used in advertising or publicity pertaining to
distribution of the software without specific, written prior
permission.

LUCENT DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
IN NO EVENT SHALL LUCENT OR ANY OF ITS ENTITIES BE LIABLE FOR ANY
SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER
IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF
THIS SOFTWARE.

        *       *       *       *       *       *       *

The author of this software is David M. Gay.

Copyright (C) 2005 by David M. Gay
All Rights Reserved

Permission to use, copy, modify, and distribute this software and its
documentation for any purpose and without fee is hereby granted,
provided that the above copyright notice appear in all copies and that
both that the copyright notice and this permission notice and warranty
disclaimer appear in supporting documentation, and that the name of
the author or any of his current or former employers not be used in
advertising or publicity pertaining to distribution of the software
without specific, written prior permission.

THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.  IN
NO EVENT SHALL THE AUTHOR OR ANY OF HIS CURRENT OR FORMER EMPLOYERS BE
LIABLE FOR ANY SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY
DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS
SOFTWARE.

        *       *       *       *       *       *       *

The author of this software is David M. Gay.

Copyright (C) 2004 by David M. Gay.
All Rights Reserved
Based on material in the rest of /netlib/fp/gdota.tar.gz,
which is copyright (C) 1998, 2000 by Lucent Technologies.

Permission to use, copy, modify, and distribute this software and
its documentation for any purpose and without fee is hereby
granted, provided that the above copyright notice appear in all
copies and that both that the copyright notice and this
permission notice and warranty disclaimer appear in supporting
documentation, and that the name of Lucent or any of its entities
not be used in advertising or publicity pertaining to
distribution of the software without specific, written prior
permission.

LUCENT DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS.
IN NO EVENT SHALL LUCENT OR ANY OF ITS ENTITIES BE LIABLE FOR ANY
SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER
IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF
THIS SOFTWARE.


=========================
Parts of the math library
=========================

Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

Developed at SunSoft, a Sun Microsystems, Inc. business.
Permission to use, copy, modify, and distribute this
software is freely granted, provided that this notice
is preserved.

        *       *       *       *       *       *       *

Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

Developed at SunPro, a Sun Microsystems, Inc. business.
Permission to use, copy, modify, and distribute this
software is freely granted, provided that this notice
is preserved.

        *       *       *       *       *       *       *

FIXME: Cephes math lib
Copyright (C) 1984-1998 Stephen L. Moshier

It sounds vague, but as to be found at
<http://lists.debian.org/debian-legal/2004/12/msg00295.html>, it gives an
impression that the author could be willing to give an explicit
permission to distribute those files e.g. under a BSD style license. So
probably there is no problem here, although it could be good to get a
permission from the author and then add a license into the Cephes files
in MinGW runtime. At least on follow-up it is marked that debian sees the
version a-like BSD one. As MinGW.org (where those cephes parts are coming
from) distributes them now over 6 years, it should be fine.

===================================
Headers and IDLs imported from Wine
===================================

Some header and IDL files were imported from the Wine project. These files
are prominent maked in source. Their copyright belongs to contributors and
they are distributed under LGPL license.

Disclaimer

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 2.1 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
Lesser General Public License for more details.
```
</details>

---

## 開発者向け

### フォルダ構成

```
AreaCut.aux2            ビルド済みのプラグイン
source/build.sh         ビルド用のスクリプト
source/src/             プラグインのソース
  core                  計算部分 (当たり判定・編集の決まり・描きかけの領域・ぼかしの式・マスクの塗り・参照用マスク・マスクの範囲と解像度)
  model                 領域のデータと保存の形
  shaders.h             ピクセルシェーダー (HLSL のソース。実行時に d3dcompiler_47.dll でコンパイル)
  host                  AviUtl2 本体とのやりとり
  filter                フィルタ処理
  editor                専用ウィンドウ
  plugin                プラグインの入口
source/test/            テスト (Linux などで動く。test/shim は Windows のヘッダーの代わり)
source/sdk/             AviUtl ExEdit2 Plugin SDK (ＫＥＮくん作)
```

### ビルド方法

Zig に含まれる clang で、Windows（x64）向けにクロスコンパイルします。Linux・macOS・Windows（WSL など sh が動く環境）でビルドできます。

```
pip install ziglang
sh source/build.sh
```

`source/build/AreaCut.aux2` ができます。

### テスト

```
cd source
g++ -O2 -std=c++20 -Isrc test/test_core.cpp src/core.cpp src/model.cpp -o test_core && ./test_core
g++ -O2 -std=c++20 -Itest/shim -Isrc test/test_host.cpp src/host.cpp src/model.cpp src/core.cpp -o test_host && ./test_host
```

`test_core` は YMM4 版と同じ確認（領域の内外・当たり判定・編集の決まり・ぼかし方）に加え、保存の形と、GPU の手順（マスクの範囲・解像度・読み方）を CPU でまねた結果が参照と同じになることを確かめます。`test_host` は保存データの分け方を確かめます。
