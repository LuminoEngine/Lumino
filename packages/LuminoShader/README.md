# lumino_shader

[Slang](https://docs.shader-slang.org/en/stable/index.html) シェーダをコンパイルし、マルチターゲット (SPIRV / WGSL / GLSL) のバイトコードとリフレクション情報を統合バイナリ (`.lcsh`) にまとめるパッケージです。

## 設計方針

シェーダリソースは更新頻度別に Descriptor Set へ分離します。
マテリアルパラメータは `$Global`（bare uniform）、システムデータは `ParameterBlock<T>` で宣言します。

```text
Set 0 ($Global / per-material) : マテリアルパラメータとテクスチャ - マテリアル切り替え時
Set 1 (per-frame)              : 時間などフレーム共通の値 - フレームに1回
Set 2 (per-view)               : カメラ - ビュー (描画パス) ごと
Set 3 (per-object)             : ワールド行列 - オブジェクトごと
```

bare uniform は `$Global`（Set 0）にまとめられ、`ParameterBlock<T>` は独立した descriptor set
（Set 1-3）にマップされます。システム ParameterBlock（Set 1-3）は `import lumino;` が提供するため、
シェーダ作者が宣言するのは Set 0 のマテリアルパラメータだけです。

> シェーダの書き方と Material API からのパラメータ設定は
> [docs/shader-conventions.md](../../docs/shader-conventions.md) を参照してください。

## シェーダの書き方

```slang
import lumino;

// マテリアルパラメータ
struct MaterialParams {
    float4 color;
    float4 specular;
};
uniform ConstantBuffer<MaterialParams> u_params;
uniform Texture2D                      u_baseTexture;
uniform SamplerState                   u_baseSampler;

[shader("vertex")]
VSOutput vsMain(VSInput input) {
    ...
}

[shader("fragment")]
float4 fsMain(VSOutput input) : SV_TARGET { ... }

#ifdef LUMINO_METADATA
{
    "passes": [
        { "name": "Forward", "vertex": "vsMain", "fragment": "fsMain" }
    ]
}
#endif
```

### WGSL の制約

Slang では書けても WGSL（WebGPU）では不正になるコードがあるので注意してください。代表例は
「非 uniform な早期 `return` / `break` の後でテクスチャをサンプリングする」パターンです。

```slang
// NG: 早期 return の後にサンプリングしている
if (input.uv.x > 0.5) { return float4(1, 0, 0, 1); }
float4 c = u_baseTexture.Sample(u_baseSampler, input.uv);   // WGSL では不正

// OK: サンプリングを分岐より前に巻き上げる
float4 c = u_baseTexture.Sample(u_baseSampler, input.uv);
if (input.uv.x > 0.5) { return float4(1, 0, 0, 1); }
```

`ShaderCompiler2` は生成した WGSL を Dawn で検証する（`WgslValidator`）ため、このパターンは
コンパイル時にエラーになります。検証のない構成でこの種のシェーダを使うと、
WebGPU 実行時にシェーダモジュールが無効になり画面が真っ黒になります。

その他のパターン（`ddx` / `fwidth`、ループ内の `break`、ヘルパ関数経由のサンプリング、
`SampleLevel` による回避など）は
[docs/shader-conventions.md の「WGSL（WebGPU）の制約」](../../docs/shader-conventions.md#wgslwebgpu-の制約)
にまとめています。

## C++ からの使い方

テストコードを参照してください。

- コンパイル: [test/Test_WgslValidation.cpp](test/Test_WgslValidation.cpp)
- リフレクション情報の取得: [test/Test_ParameterBlock.cpp](test/Test_ParameterBlock.cpp)
- シリアライズ / デシリアライズ: [test/Test_ParameterBlock.cpp](test/Test_ParameterBlock.cpp), [test/TestHelper.hpp](test/TestHelper.hpp)
