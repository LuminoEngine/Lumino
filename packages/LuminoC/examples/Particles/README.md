# Particles

LuminoC のパーティクル定義、コマンド送信、シミュレーション、描画を使ったサンプルです。
Lumino の呼び出しには C API だけを使い、外部の画像やエフェクトファイルは必要ありません。

## 実行方法

Lumino のルートで、examples を有効にした既存のビルドディレクトリを使います。

```powershell
cmake --build build/lumino-x64-windows --config Release --target LuminoC-Particles --parallel
$exe = "./build/lumino-x64-windows/packages/LuminoC/examples/Particles/Release/LuminoC-Particles.exe"
& $exe
```

引数なしでは、次の 5 種類を 10 秒ごとに切り替えます。画面左上に現在の名前と粒数を表示します。
ウィンドウを閉じると終了します。

| 引数 | 内容 |
| --- | --- |
| `fire` | 煙、炎、上昇する火の粉を重ねた焚火 |
| `explosion` | 煙、火球、重力で落下する火花を 3 秒ごとに放出する爆発 |
| `fantasy` | 青緑から紫へ変化し、横に揺れながらゆっくり漂う光の粒 |
| `rain` | 画面全体に降る斜めの雨。速度に沿って雨筋を伸ばし、画面外で消す |
| `snow` | 奥・中間・手前の 3 層の雪。手前ほど大きく速く、左右に揺れながら降り、画面外で消す |

引数を指定すると、そのエフェクトを表示し続けます。

```powershell
& $exe fire
& $exe explosion
& $exe fantasy
& $exe rain
& $exe snow
```

動作確認で一定フレーム数の描画後に終了する場合は `--frames` を付けます。

```powershell
& $exe explosion --frames 180
```

## 設定の編集

[Main.cpp](Main.cpp) の冒頭にある `MakeFire`、`MakeExplosion`、`MakeFantasy`、`MakeRain`、`MakeSnow` が設定です。
放出数、寿命、初速度、加速度、揺れ、サイズカーブ、色と透明度のグラデーションを編集できます。
キーは寿命の割合 `0 - 1` の昇順に並べ、サイズと色のキー配列は空にしないでください。

雨と雪はカメラ矩形を基準に放出し、画面外の粒を取り除いて補充し続ける天候表現です。
雪は上辺から放出し、事前にシミュレーションを進めるため、表示直後から画面全体に降っています。
`MakeSnow` の `distant`、`middle`、`nearby` は奥・中間・手前の層です。`rate` で降雪量、`velocityY` で落下速度、
`velocityX` で風、`swayAmplitude` と `swayPeriod` で横揺れの大きさと周期を調整できます。

カメラは Orthographic (正射影) なので、Z 座標を変えるだけでは遠い粒が小さくなりません。
雪は層ごとにサイズと画面上の落下速度を設定し、奥行きを表現しています。
奥から手前の順に描き、手前は明るく、横揺れも大きくしています。

| 層 | 粒の幅・高さ (px、透明な縁を含む) | 落下速度 (px/秒) |
| --- | --- | --- |
| 奥 (`distant`) | 2.2 - 4.5 | 20 - 32 |
| 中間 (`middle`) | 6.4 - 12.2 | 60 - 85 |
| 手前 (`nearby`) | 22.4 - 36.8 | 160 - 240 |

座標は画面中央が原点の Y-Up です。速度は px/秒、加速度は px/秒の二乗です。
`size` はテクスチャの倍率で、光の粒は 32 x 32 px、雨筋は 4 x 32 px を基準とします。
`colorOverLife` の色は RGBA で、最後の値が透明度です。

[ParticleHelpers.h](ParticleHelpers.h) は、このサンプルの設定を C API が受け取る LNPE v1 バイナリに変換し、
テクスチャを生成する補助コードです。汎用のエフェクトコンパイラではありません。
生成したバイナリを `LNParticleEffectDesc_CreateFromBinary` で読み、
`LNParticleWorld_Submit` で再生と初期設定を送り、フレームごとに `LNParticleWorld_Update` と
`LNRenderer_DrawParticles` を呼びます。
煙と雨と雪はアルファ合成、炎と光の粒は加算合成で描画します。
シーンの切り替えと終了時には `LNGraphicsContext_WaitIdle` で GPU の描画完了を待ってから、
マテリアルなどのリソースを解放します。
