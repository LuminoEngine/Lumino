# ARCHITECTURE

Lumino のレイヤー構造、パッケージ構成、シェーダパイプラインをまとめたドキュメントです。
各機能の詳細は、各パッケージの README や `docs/` 以下のドキュメントを参照してください。

## 古い実装と教訓

設計思想の背景 (FFI として提供する理由、旧実装からの教訓など) です。

`legacy` フォルダに入っているのは旧バージョンの Lumino です。
DirectX12 や Vulkan をバックエンドとしつつ、DirectX9 時代のグラフィックス API に似たものを提供するつもりで開発していました。
しかし、レンダリング中にリソースを変更するなどのために、極めて複雑なコードになってしまいました。
またネイティブ API を頻繁に呼び出すため、WASM では 2 つのオーバーヘッドが無視できなくなりました。
JavaScript から Lumino の API を呼び出すオーバーヘッドと、C++ から JavaScript 側の WebGL や WebGPU の関数を呼び出すオーバーヘッドです。

ここから得られた教訓は、事前確保した共有メモリを活用し、API 関数の呼び出し回数を可能な限り抑えることです。
WebGPU の API 設計はその参考になります。
テクスチャなどのリソースは事前に確保、構築しておきます。
描画のコマンドリストは JavaScript 側で Uint8Array などのバイナリとして組み立て、C++ 側へはまとめて送ります。

## コアモジュールのメモリ使用の注意点

C/C++ で実装されている次のモジュールはコアモジュールに該当します。
これらは WASM にコンパイルされ、JavaScript から呼び出されることを想定しています。

- packages/LuminoBase
- packages/LuminoCore
- packages/LuminoC

2026 年の時点では、WASM は 32bit アドレス空間で動作し、環境によってはメモリの上限がさらに小さく制限されることもあります。
デバイスロスト時にリソースを再アップロードするため、ビットマップデータなどをキャッシュすることがあります。
これらはできるだけ C/C++ 側ではなく JavaScript 側で管理してください。

## レイヤー構造

Lumino は、ネイティブ (C++) のコアエンジンと、それを FFI 経由で呼び出す TypeScript / WebAssembly バインディングで構成されます。
クライアントアプリケーションは `luminojs` を介して Lumino を利用します。

```
[クライアントアプリケーション (ゲームエンジン / エディタ等)]
        | import * as LUMINO from "luminojs"
        v
[luminojs (TypeScript / WebAssembly バインディング)]
  Runtime (cwrap で C-API をバインド, ASYNCIFY 初期化)
  クラスラッパー (Texture/Material/Mesh/Camera/Renderer)
  ResidencyManager (GPU リソースの遅延生成 + 自動 evict)
  構造体を SIZEOF_* 定数で WASM 線形メモリへ手動シリアライズ
        | FFI (C-API 呼び出し)
        v
[LuminoC (C API / FFI 境界)]
  lumino.h (LN<Type>_<Verb> 命名, LNResult + out ハンドル)
  LuminoAPI.cpp (C++ 実装への橋渡し)
        v
[LuminoCore]
  Runtime/ObjectRegistry (世代付きハンドル)
  Graphics/Renderer (パス管理, 動的 UBO, BindGroup キャッシュ, ステンシル)
  Graphics/Batch (SortKey, スプライト頂点生成, マテリアル境界分割)
  Graphics/Material・PipelineCache・DynamicUniformAllocator
  rhi/ (WebGPU 準拠の RHI 抽象)
    rhi/vulkan (デスクトップ既定)
    rhi/webgpu (WASM/ブラウザ + デスクトップ Dawn)
    rhi/webgl2 (WASM/ブラウザ + デスクトップ ANGLE)
        v
[LuminoBase] RefObject/Ref, Result (tl::expected), Logger, math
[LuminoShader] ShaderCompiler2 (Slang + SPIRV-Cross, 5 ターゲット同時コンパイル), UnifiedShaderSerializer2 (.lcsh)
```

## パッケージ一覧

| パッケージ | 役割 | 詳細 |
|---|---|---|
| [LuminoBase](packages/LuminoBase/README.md) | 参照カウント (RefObject/Ref)、Result、Logger、数学 (Matrix4x4 など) の共通基盤 | [README](packages/LuminoBase/README.md) |
| [LuminoShader](packages/LuminoShader/README.md) | Slang シェーダコンパイラのラッパーと `.lcsh` バイナリフォーマット | [README](packages/LuminoShader/README.md) / [ARCHITECTURE](packages/LuminoShader/ARCHITECTURE.md) |
| [LuminoCore](packages/LuminoCore/README.md) | RHI (WebGPU 準拠の抽象、Vulkan/WebGPU/WebGL2 バックエンド) と描画の中核 (Renderer/Batch/Material/PipelineCache) | [README](packages/LuminoCore/README.md) |
| [LuminoC](packages/LuminoC/README.md) | C API (FFI 境界、`lumino.h` が公開契約) | [README](packages/LuminoC/README.md) |
| [luminojs](packages/luminojs/README.md) | TypeScript / WebAssembly バインディング | [README](packages/luminojs/README.md) |
| [luminosc](packages/luminosc/README.md) | シェーダコンパイラ CLI (`.slang` を `.lcsh` へクロスコンパイル) | [README](packages/luminosc/README.md) |

| luminojs-examples | `luminojs` を使った Vite サンプル集 | - |

## パッケージの依存関係

矢印はリンク依存 (`target_link_libraries`) を表し、依存する側から依存される側へ向かっています。

```
 [luminojs-examples]                  [luminosc]
          |                               |
          v                               |
     [luminojs]                           |
          |                               |
          v                               |
      [LuminoC]                           |
          |                               |
          v                               v
    [LuminoCore] ------------------>[LuminoShader]
          |                               |
          +-------->[LuminoBase]<---------+
```

## シェーダパイプライン

```
*.slang --(luminosc / Slang)--> *.lcsh (SPIR-V + DXIL + WGSL + Metal + GLSL ES 300 を 1 つに束ねたバイナリ + リフレクション情報)
                                *.lcsh.inl (C++ にバイトコードを埋め込むための hex 配列)
```

GLSL ES 300 は、SPIR-V を SPIRV-Cross で変換して生成します。

- 組み込みシェーダ (Unlit/BasicLit/StencilMask など): デスクトップの CMake ビルドで `luminosc` を使って生成されます。
- サンプルやアプリ側のシェーダ: `luminosc` CLI で事前コンパイルし、生成された `.lcsh` を利用します。
- ランタイムコンパイル (デスクトップ, `LUMINO_USE_SLANG` 有効時): `.slang` ソースを実行時にコンパイルして `Material` を作成することもできます。WASM ビルドではこの経路は使えません。
- シェーダの書き方とパラメータ設定: [docs/shader-conventions.md](docs/shader-conventions.md)
- 座標系や行列などグラフィックスの基本規約: [docs/graphics-conventions.md](docs/graphics-conventions.md)
- `.lcsh` バイナリフォーマットの詳細: [LuminoShader/README.md](packages/LuminoShader/README.md), [LuminoShader/ARCHITECTURE.md](packages/LuminoShader/ARCHITECTURE.md)
