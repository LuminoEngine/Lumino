# luminojs

Lumino グラフィックスエンジンの TypeScript / WebAssembly バインディングです。

`luminojs` は、Emscripten で WebAssembly にコンパイルされた Lumino レンダリングエンジンの TypeScript API を提供します。ネイティブ C/C++ 版と同じコアエンジンを使用して、ブラウザ上で GPU アクセラレーションによる 2D/3D レンダリングを実現します。

## ビルド方法

リポジトリルートの README.md を参照してください。

## 使い方

```ts
import { Runtime, GraphicsContext } from "luminojs";

// WASM モジュールをロードし、C-API 関数をバインドし、Lumino インスタンスを初期化する。
// アプリケーションの起動時に一度だけ呼び出す。
await Runtime.initialize();

// HTML canvas に紐づく GraphicsContext を作成する。
const ctx = await GraphicsContext.createFromCanvas("#my-canvas");

function frame() {
    const { renderer } = ctx.beginFrame();
    // ...renderer を使った描画コマンド...
    ctx.endFrame();
    requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
```

`Runtime.initialize()` は WASM モジュールのロード、C-API 関数の `cwrap` バインド、C++ 側との
ABI レイアウト検証 (構造体サイズの照合)、`LNInstance_Initialize` の呼び出しまでを行います。
動作するサンプルは [luminojs-examples](../luminojs-examples) を参照してください。

### カスタムシェーダと Material の共有

コンパイル済みシェーダ (`.lcsh`) は `Shader` として読み込み、そこから `Material` を作ります。
`Shader` が GPU シェーダモジュールとパイプラインレイアウトを保持し、そこから作った
`Material` はすべてそれを共有します。

```ts
import { Material, Shader } from "luminojs";

const resp = await fetch("/bloom.lcsh");
const bloomShader = Shader.createFromCompiledShader(new Uint8Array(await resp.arrayBuffer()));

// 描画箇所ごとに Material を作る (GPU シェーダモジュールは共有される)
const bloomA = Material.createFromShader(bloomShader);
const bloomB = Material.createFromShader(bloomShader);
bloomA.setFloat4("u_params", [1, 0, 0, 0]);
bloomB.setFloat4("u_params", [0, 1, 0, 0]);
```

Material のパラメータは同一フレーム内では後勝ちになります (パラメータがマテリアル単位の
uniform buffer に載り、フレームスロットがフレーム単位のため)。そのため
**「1 フレーム内で異なるパラメータで描く箇所の数」だけ Material が必要**です。
ポストエフェクトを Viewport ごとに掛ける場合や、テクスチャごとに Material を分ける場合は、
`Shader` を 1 つだけ作ってそこから Material を量産してください。

`Material.createFromCompiledShader(data)` も引き続き使えますが、呼び出しごとに専用の
`Shader` を作るため、同一シェーダで複数の Material を作る用途には向きません。

共有できているかは `getProfiler().shaderPassCount` で計測できます (下記)。

### テクスチャのサンプリング設定

テクスチャのフィルタリングとアドレッシングは `Material` に設定します。
既定は `TextureFilterMode.Linear` + `TextureAddressMode.ClampToEdge` です。

```ts
import { Material, TextureAddressMode, TextureFilterMode } from "luminojs";

// ドット絵を拡大表示する: 補間でボケないよう Nearest にする。
const sprite = Material.createUnlit();
sprite.setSamplerState(TextureFilterMode.Nearest, TextureAddressMode.ClampToEdge);

// ポストエフェクト: 画面端の近傍をサンプルしても反対側の端から回り込まない
// (既定が ClampToEdge)。タイリングさせたいノイズだけスロット単位で上書きする。
const bloom = Material.createFromCompiledShader(bloomShaderData);
bloom.setNamedSamplerState("u_noiseTexture", TextureFilterMode.Nearest, TextureAddressMode.Repeat);
```

`setNamedSamplerState` の名前にはシェーダの `Texture2D` 変数名を指定します
(ペアの `SamplerState` 変数名ではありません)。詳細は
[shader-conventions.md](../../docs/shader-conventions.md) を参照してください。

### プロファイリング

`GraphicsContext.getProfiler()` で、ドローコール数、FPS、フレーム時間、シェーダパス数を
取得できます。各値の意味と呼び出しタイミングの注意点は `getProfiler()` と
`GraphicsProfiler` の JSDoc を参照してください。

```ts
import type { GraphicsProfiler } from "luminojs";

function frame() {
    const info = ctx.beginFrame();
    if (info) {
        // ...描画...
        ctx.endFrame();

        // endFrame の後に読むこと。直前に描画し終えたフレームの計測値が得られる。
        const p: GraphicsProfiler = ctx.getProfiler();
        hud.textContent =
            `${p.drawCallCount} draws / ${p.fps.toFixed(1)} fps / ${p.lastFrameTimeMs.toFixed(2)} ms`;
    }
    requestAnimationFrame(frame);
}
```

Material が Shader を共有できているかは、Material を増やしたときの `shaderPassCount` の
増分で確認します。

```ts
const before = ctx.getProfiler().shaderPassCount;
for (let i = 0; i < 8; i++) materials.push(Material.createFromShader(shader));
// ...1 フレーム描画する (GPU リソースは初回描画時に遅延生成される)...
console.log(ctx.getProfiler().shaderPassCount - before);  // 共有できていれば 0
```

### パーティクル

エフェクト 1 つを JSON (`IParticleEffect`) で定義し、`ParticleEffectDesc.compile` で C++ へ 1 回だけ送ります。
シミュレーションと頂点の組み立ては C++ 側で行い、1 フレームの FFI は粒の数によらず
`world.update()` の 2 回 (コマンドの Submit と Update) と、描画器ごとの `drawParticles` だけです。

```ts
import { ParticleEffectDesc, ParticleWorld, upgradeParticleEffect } from "luminojs";

const desc = ParticleEffectDesc.compile(upgradeParticleEffect(json)); // 警告は Logger に出る
desc.setTexture(0, texture);              // 粒の大きさ 1 = テクスチャのコマ 1 つ分

const world = new ParticleWorld({ maxParticles: 20000, maxInstances: 256, stepHz: 60 });
const fx = world.spawn(desc, { seed: 42 });
fx.capacityScale = 0.6;
fx.setParam("wind", [120, 0]);            // 名前からスロットへの解決は compile 時に済んでいる
fx.prewarm(4);

// 毎フレーム
world.setCameraRect(x, y, w, h);          // shape: cameraRect / kill.outsideCamera が使う
world.update(dt);                         // たまったコマンドを送ってから進める (FFI 2 回)
renderer.drawParticles(material, fx, 0, zIndex, transform); // 描画器 1 つにつき FFI 1 回
```

- 座標系は Lumino の空間 (Y-Up の右手系)、角度は反時計回りが正です。`Camera.setOrthographic2D` (Y-Down) で
  描くときは、`transform` に y と z を反転する行列 (`Matrix4x4.makeScale(1, -1, -1)` など) を掛けます。
- テクスチャ・ブレンド・照明は描画時に渡す Material で決まり、C++ の定義は GPU リソースを持ちません。
  `desc.renderers[i]` (texture / blend / lit / filter) と `fx.isRendererLit(i)` をもとに、
  描画器ごと・照明の ON/OFF ごとに Material を用意してください。
  定義の `blend: "normal"` は半透明の重ね合わせなので、Material は `BlendMode.Alpha` などにします
  (`BlendMode.Normal` は不透明です)。
- 粒の数 (`fx.particleCount`) と終了状態 (`fx.destroyed` / `fx.finished`) は、C++ が書いた共有状態を
  `update()` のときに読みます (1 フレーム遅れ)。`stop()` のあと粒がなくなると自動で破棄されます。
- 同じシードと同じ操作なら、ネイティブと WASM で同じ結果になります (乱数は状態を持たないハッシュ)。

動作するサンプルは luminojs-examples の `particles` を参照してください。

## テスト

実際にロードする WASM バイナリを検証するスモークテストがあります (Playwright + Chromium)。

```sh
npm run test:smoke
```

実行前提と採用方式の詳細は [test/smoke/README.md](test/smoke/README.md) を参照してください。
