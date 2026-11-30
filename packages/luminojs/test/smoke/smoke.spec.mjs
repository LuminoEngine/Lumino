// luminojs WASM スモークテスト
//
// ブラウザが実際にロードする経路で WASM (LuminoC.wasm) を読み込み、API の疎通を検証する
//
// ADR: Playwright + フル Chromium (channel: "chromium") を使う
//  - LuminoC.mjs は -sENVIRONMENT=web でビルドされており、素の Node では instantiate に失敗する
//  - Runtime.initialize() は WebGPU が必須で、Node には WebGPU が無い
//
// 実行前提はこのディレクトリの README.md を参照。

import { test, expect } from "@playwright/test";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { startStaticServer } from "./static-server.mjs";
import { makePng } from "./make-png.mjs";

// このファイルは test/smoke/ にあるため、../../ が luminojs パッケージルート
const packageRoot = path.resolve(fileURLToPath(new URL("../../", import.meta.url)));

// コンパイル済みシェーダ (.lcsh)
// デスクトップの CMake ビルドで luminosc が生成するものを読み、WebGPU (WGSL) ターゲットのカスタムシェーダ経路を検証する
const COMPILED_SHADER = fs.readFileSync(
    path.resolve(packageRoot, "../LuminoCore/shaders/Unlit.lcsh"));

// パーティクルの決定論の検証に使う定義 (Test_Particle.cpp の LoadsFixtureFromLuminojs と共有する)
const PARTICLE_SAMPLE = JSON.parse(fs.readFileSync(
    path.resolve(packageRoot, "../LuminoCore/test/assets/particle-sample.json"), "utf-8"));
// ネイティブで同じ手順を踏んだときの状態のハッシュ (変わったら両方を更新すること)
const PARTICLE_SAMPLE_NATIVE_HASH = 0xbb31d46a;

// 既知のピクセル値を持つ 2x2 PNG (上から下、左から右の順に並ぶ RGBA8)
//   (0,0)=赤  (1,0)=緑
//   (0,1)=青  (1,1)=白
const TEST_PNG = makePng(
    2,
    2,
    Buffer.from([
        255, 0, 0, 255, /**/ 0, 255, 0, 255,
        0, 0, 255, 255, /**/ 255, 255, 255, 255,
    ]),
);

// WebGPU が使えない環境で initialize の検証をどう扱うかのフラグ
//   false (既定): skip しない (WebGPU が使えない環境ではテストが失敗する)
//   true        : WebGPU アダプタが取得できない環境では initialize の検証を skip する
// 環境変数 LUMINO_SMOKE_SKIP_NO_WEBGPU=1 でも true にできる
const SKIP_INITIALIZE_WHEN_NO_WEBGPU =
    false || process.env.LUMINO_SMOKE_SKIP_NO_WEBGPU === "1";

// beforeAll で WASM を一度だけロードして初期化し、各 API の結果をここに集約する
// WASM ロードは -O0 -g3 のため数秒かかる
let result;
let server;

test.beforeAll(async ({ browser }) => {
    server = await startStaticServer(packageRoot);

    const page = await browser.newPage();
    // ブラウザ側のログを Node 側へ中継 (失敗時の診断用)
    page.on("console", (msg) => console.log(`[browser:${msg.type()}]`, msg.text()));
    page.on("pageerror", (err) => console.log("[browser:pageerror]", err.message));

    await page.goto(server.baseURL + "/");

    result = await page.evaluate(async ({ pngBytes, shaderBytes, particleSample }) => {
        const res = {
            moduleLoaded: false,
            loadError: null,
            webgpuAvailable: false,
            initialize: {},
            helloTest: {},
            buildTimestamp: {},
            decodeImage: {},
            profilerExport: {},
            profiler: { attempted: false },
            sharedShader: { attempted: false },
            deviceLost: { attempted: false },
            particles: { attempted: false },
        };

        // WebGPU アダプタの有無を先に調べる (skip 判定用)
        // アダプタはあるのに initialize が落ちる場合は実装バグなので、initialize の成否とは分けて扱う
        try {
            res.webgpuAvailable =
                "gpu" in navigator && !!(await navigator.gpu.requestAdapter());
        } catch {
            res.webgpuAvailable = false;
        }

        let Runtime;
        try {
            ({ Runtime } = await import(location.origin + "/lib/luminojs.mjs"));
            res.moduleLoaded = true;
        } catch (e) {
            res.loadError = String(e && e.stack ? e.stack : e);
            return res;
        }

        // 1. Runtime.initialize()
        //    WASM ロード + 全 C-API バインド + 構造体レイアウト照合 + LNInstance_Initialize
        //    initialize が成功すること自体が構造体レイアウト照合の成功を意味する
        try {
            await Runtime.initialize();
            res.initialize = { ok: true, initialized: Runtime.initialized };
        } catch (e) {
            res.initialize = { ok: false, error: String(e && e.message ? e.message : e) };
        }

        // 2. LNHelloTest(42) == 42
        //    公開ラッパは無いので、Runtime.module 経由で直接呼ぶ
        try {
            const hello = Runtime.module.cwrap("LNHelloTest", "number", ["number"]);
            res.helloTest = { ok: true, value: hello(42) };
        } catch (e) {
            res.helloTest = { ok: false, error: String(e && e.message ? e.message : e) };
        }

        // 3. getBuildTimestamp() が空でない文字列を返す
        try {
            const ts = Runtime.getBuildTimestamp();
            res.buildTimestamp = { ok: true, value: ts };
        } catch (e) {
            res.buildTimestamp = { ok: false, error: String(e && e.message ? e.message : e) };
        }

        // 4. 画像デコード (GPU 非依存)
        try {
            const decoded = Runtime.decodeImage(new Uint8Array(pngBytes));
            res.decodeImage = {
                ok: true,
                width: decoded.width,
                height: decoded.height,
                length: decoded.pixels.length,
                firstPixel: Array.from(decoded.pixels.slice(0, 4)),
            };
        } catch (e) {
            res.decodeImage = { ok: false, error: String(e && e.message ? e.message : e) };
        }

        // 5. LNDebug_GetGraphicsProfiler が WASM にエクスポートされている (GPU 非依存)
        //    無効ハンドルを渡すと LN_ERROR_INVALID_HANDLE (-4) が返るので、WebGPU デバイスが無い環境でも確認できる
        try {
            const m = Runtime.module;
            const getStructSize = m.cwrap("LNDebug_GetStructSize", "number", ["string", "number"]);
            const getProfiler = m.cwrap("LNDebug_GetGraphicsProfiler", "number", ["number", "number"]);

            const outPtr = m._malloc(16);
            try {
                // 実バイナリが報告する sizeof(LNGraphicsProfiler)
                const sizeRc = getStructSize("LNGraphicsProfiler", outPtr);
                const wasmSize = new Uint32Array(m.HEAPU8.buffer, outPtr, 1)[0];

                // 無効ハンドル (0) での呼び出し (エクスポートされていなければ cwrap の時点で例外になる)
                const invalidRc = getProfiler(0, outPtr);

                res.profilerExport = { ok: true, sizeRc, wasmSize, invalidRc };
            } finally {
                m._free(outPtr);
            }
        } catch (e) {
            res.profilerExport = { ok: false, error: String(e && e.message ? e.message : e) };
        }

        // 6. GraphicsContext.getProfiler()
        //    WASM 経路での疎通と、スプライトのバッチングが drawCallCount に反映されることを検証する
        if (res.initialize.ok && res.webgpuAvailable) {
            res.profiler.attempted = true;
            try {
                const { GraphicsContext, Camera, Material, Matrix4x4, LoadOp } =
                    await import(location.origin + "/lib/luminojs.mjs");

                const canvas = document.createElement("canvas");
                canvas.id = "lumino_profiler_canvas";
                canvas.width = 64;
                canvas.height = 64;
                document.body.appendChild(canvas);

                const ctx = await GraphicsContext.createFromCanvas("#lumino_profiler_canvas");
                const camera = Camera.create();
                camera.setOrthographic2D(64, 64, -100, 100);
                const material = Material.createUnlit();
                const nextFrame = () => new Promise((r) => requestAnimationFrame(r));

                // 同一マテリアルのスプライトを spriteCount 枚描画し、endFrame 後のプロファイラ値を返す
                const renderSprites = async (spriteCount) => {
                    const f = ctx.beginFrame();
                    if (!f) throw new Error("beginFrame returned null");
                    f.renderer.beginRenderPass(ctx, {
                        colorAttachments: [{ clearColor: [0, 0, 0, 1], loadOp: LoadOp.Clear }],
                    }, camera);
                    for (let i = 0; i < spriteCount; i++) {
                        f.renderer.drawSprite(
                            material, 0,
                            Matrix4x4.makeTranslation(i, 0, 0),
                            0, 0, 1, 1, 0.5, 0.5,
                            0, 0, 1, 1,
                            1, 1, 1, 1);
                    }
                    f.renderer.endRenderPass();
                    ctx.endFrame();
                    // fps / lastFrameTimeMs は endFrame の中で更新されるため、endFrame の後に読む
                    const p = ctx.getProfiler();
                    await nextFrame();
                    return p;
                };

                // 1 フレーム目は初期化コストで計測値が安定しないため捨てる
                await renderSprites(1);
                const one = await renderSprites(1);
                const many = await renderSprites(16);

                res.profiler = {
                    attempted: true,
                    ok: true,
                    one,
                    many,
                    keys: Object.keys(one).sort(),
                };
            } catch (e) {
                res.profiler = {
                    attempted: true,
                    ok: false,
                    error: String(e && e.stack ? e.stack : e),
                };
            }
        }

        // 6b. Shader の共有 (WebGPU / WGSL 経路)
        //     1 つの Shader から Material を複数作っても shaderPassCount が増えないことを検証する
        if (res.initialize.ok && res.webgpuAvailable) {
            res.sharedShader.attempted = true;
            try {
                const { GraphicsContext, Camera, Material, Shader, Matrix4x4, LoadOp } =
                    await import(location.origin + "/lib/luminojs.mjs");

                const canvas = document.createElement("canvas");
                canvas.id = "lumino_sharedshader_canvas";
                canvas.width = 64;
                canvas.height = 64;
                document.body.appendChild(canvas);

                const ctx = await GraphicsContext.createFromCanvas("#lumino_sharedshader_canvas");
                const camera = Camera.create();
                camera.setOrthographic2D(64, 64, -100, 100);
                const nextFrame = () => new Promise((r) => requestAnimationFrame(r));

                // 渡されたマテリアルをすべて描画して 1 フレーム進め、shaderPassCount を返す
                // GPU リソースは初回描画時に作成されるため、描画してから測る
                const drawAndCount = async (materials) => {
                    const f = ctx.beginFrame();
                    if (!f) throw new Error("beginFrame returned null");
                    f.renderer.beginRenderPass(ctx, {
                        colorAttachments: [{ clearColor: [0, 0, 0, 1], loadOp: LoadOp.Clear }],
                    }, camera);
                    const xf = Matrix4x4.makeTranslation(0, 0, 0);
                    for (const mat of materials) {
                        f.renderer.drawSprite(
                            mat, 0, xf,
                            0, 0, 8, 8, 0.5, 0.5,
                            0, 0, 1, 1,
                            1, 1, 1, 1);
                    }
                    f.renderer.endRenderPass();
                    ctx.endFrame();
                    const count = ctx.getProfiler().shaderPassCount;
                    await nextFrame();
                    return count;
                };

                const shader = Shader.createFromCompiledShader(new Uint8Array(shaderBytes));

                // 1 つ目の Material を描画 (ここでシェーダモジュールが作られる)
                const shared = [Material.createFromShader(shader)];
                const countAfterFirst = await drawAndCount(shared);

                // 同じ Shader から Material を 4 つ追加 (パラメータも個別に設定する)
                for (let i = 0; i < 4; i++) {
                    const mat = Material.createFromShader(shader);
                    mat.setColor(i / 4, 1 - i / 4, 0.5, 1);
                    shared.push(mat);
                }
                const countAfterShared = await drawAndCount(shared);

                // 比較: createFromCompiledShader は Material ごとに新規生成する
                const standalone = [];
                for (let i = 0; i < 4; i++) {
                    standalone.push(Material.createFromCompiledShader(new Uint8Array(shaderBytes)));
                }
                const countAfterStandalone = await drawAndCount(standalone);

                res.sharedShader = {
                    attempted: true,
                    ok: true,
                    countAfterFirst,
                    countAfterShared,
                    countAfterStandalone,
                };
            } catch (e) {
                res.sharedShader = {
                    attempted: true,
                    ok: false,
                    error: String(e && e.stack ? e.stack : e),
                };
            }
        }

        // 7. デバイスロスト自動復旧
        //    実 WebGPU デバイスを破棄し (deep シミュレーション)、フレームループを回すだけで描画が再開できることを検証する
        if (res.initialize.ok && res.webgpuAvailable) {
            res.deviceLost.attempted = true;
            try {
                const { GraphicsContext, Camera, LoadOp } =
                    await import(location.origin + "/lib/luminojs.mjs");

                const canvas = document.createElement("canvas");
                canvas.id = "lumino_devicelost_canvas";
                canvas.width = 64;
                canvas.height = 64;
                document.body.appendChild(canvas);

                const ctx = await GraphicsContext.createFromCanvas("#lumino_devicelost_canvas");
                const camera = Camera.create();

                const renderOnce = (frameInfo) => {
                    frameInfo.renderer.beginRenderPass(ctx, {
                        colorAttachments: [{ clearColor: [0, 0, 1, 1], loadOp: LoadOp.Clear }],
                    }, camera);
                    frameInfo.renderer.endRenderPass();
                    ctx.endFrame();
                };
                const nextFrame = () => new Promise((r) => requestAnimationFrame(r));

                // 正常フレームを数回描画 (前提確認)
                for (let i = 0; i < 3; i++) {
                    const f = ctx.beginFrame();
                    if (!f) throw new Error("beginFrame returned null before simulate");
                    renderOnce(f);
                    await nextFrame();
                }

                // デバイスロストをシミュレート (deep: 実際にデバイスを破棄する)
                const simulate = Runtime.module.cwrap(
                    "LNDebug_SimulateDeviceLost", "number", ["number"]);
                const simRc = simulate(1);

                // フレームループを回し続けるだけで自動復旧すること
                // アダプタ/デバイスの再取得はイベントループ経由で解決されるため、フレーム間で rAF により制御を返す
                let restoredCount = 0;
                ctx.onDeviceRestored = () => restoredCount++;
                let nullFrames = 0;
                let recovered = false;
                for (let i = 0; i < 600; i++) {
                    const f = ctx.beginFrame();
                    if (f) {
                        renderOnce(f);
                        recovered = true;
                        break;
                    }
                    nullFrames++;
                    await nextFrame();
                }

                // 復旧後も継続して描画できること
                let postFrames = 0;
                for (let i = 0; i < 3; i++) {
                    await nextFrame();
                    const f = ctx.beginFrame();
                    if (f) {
                        renderOnce(f);
                        postFrames++;
                    }
                }

                res.deviceLost = {
                    attempted: true,
                    ok: true,
                    simRc,
                    nullFrames,
                    recovered,
                    restoredCount,
                    postFrames,
                };
            } catch (e) {
                res.deviceLost = {
                    attempted: true,
                    ok: false,
                    error: String(e && e.stack ? e.stack : e),
                };
            }
        }

        // 8. パーティクル (GPU 非依存)
        //    ネイティブと同じシード、同じ手順で進めた状態のハッシュを求める
        if (res.initialize.ok) {
            res.particles.attempted = true;
            try {
                const { ParticleEffectDesc, ParticleWorld, upgradeParticleEffect } =
                    await import(location.origin + "/lib/luminojs.mjs");
                const desc = ParticleEffectDesc.compile(upgradeParticleEffect(particleSample));
                const world = new ParticleWorld({ maxParticles: 10000, maxInstances: 16, stepHz: 60 });
                world.setCameraRect(0, -720, 1280, 720);
                const fx = world.spawn(desc, { seed: 42 });
                for (let i = 0; i < 120; i++) {
                    world.update(1 / 60);
                }
                res.particles = {
                    attempted: true,
                    ok: true,
                    hash: world.getStateHash(fx) >>> 0,
                    particleCount: fx.particleCount,
                };
                world.dispose();
                desc.dispose();
            } catch (e) {
                res.particles = { attempted: true, ok: false, error: String(e && e.stack ? e.stack : e) };
            }
        }

        return res;
    }, { pngBytes: Array.from(TEST_PNG), shaderBytes: Array.from(COMPILED_SHADER), particleSample: PARTICLE_SAMPLE });

    await page.close();
});

test.afterAll(async () => {
    if (server) {
        await new Promise((resolve) => server.server.close(resolve));
    }
});

test("WASM モジュール (LuminoC.mjs/.wasm) がブラウザでロードできる", () => {
    expect(result.loadError, "module load error").toBeNull();
    expect(result.moduleLoaded).toBe(true);
});

test("Runtime.initialize() が成功する (WASM ロード + LNInstance_Initialize + ABI照合#10)", () => {
    // SKIP_INITIALIZE_WHEN_NO_WEBGPU が true かつ WebGPU アダプタが無い環境でのみ skip する
    test.skip(
        SKIP_INITIALIZE_WHEN_NO_WEBGPU && !result.webgpuAvailable,
        "WebGPU アダプタが利用できない環境のため skip (SKIP_INITIALIZE_WHEN_NO_WEBGPU=true)");

    // 構造体サイズ照合は initialize 内で走るため、error が null であることが照合成功の確認を兼ねる
    expect(result.initialize.error ?? null, "initialize error").toBeNull();
    expect(result.initialize.ok).toBe(true);
    expect(result.initialize.initialized).toBe(true);
});

test("LNHelloTest(42) が 42 を返す", () => {
    expect(result.helloTest.error ?? null, "helloTest error").toBeNull();
    expect(result.helloTest.value).toBe(42);
});

test("getBuildTimestamp() が空でない文字列を返す", () => {
    expect(result.buildTimestamp.error ?? null, "buildTimestamp error").toBeNull();
    expect(typeof result.buildTimestamp.value).toBe("string");
    expect(result.buildTimestamp.value.length).toBeGreaterThan(0);
});

test("decodeImage() が小さな PNG を期待どおりの RGBA ピクセルにデコードする", () => {
    expect(result.decodeImage.error ?? null, "decodeImage error").toBeNull();
    expect(result.decodeImage.width).toBe(2);
    expect(result.decodeImage.height).toBe(2);
    // RGBA8 なので幅 * 高さ * 4 バイト
    expect(result.decodeImage.length).toBe(2 * 2 * 4);
    // 先頭ピクセル (左上) は赤
    expect(result.decodeImage.firstPixel).toEqual([255, 0, 0, 255]);
});

// GPU 非依存なので、WebGPU が使えない環境でも実行される
test("LNDebug_GetGraphicsProfiler が WASM にエクスポートされている", () => {
    expect(result.profilerExport.error ?? null, "profilerExport error").toBeNull();
    expect(result.profilerExport.ok).toBe(true);

    // LNDebug_GetStructSize が LNGraphicsProfiler を認識する (LN_OK = 0)
    expect(result.profilerExport.sizeRc).toBe(0);
    // wasm32 での sizeof(LNGraphicsProfiler) = int32 + float + float + int32 + int32 + uint32
    // types.ts の SIZEOF_GRAPHICS_PROFILER と一致していなければならない
    expect(result.profilerExport.wasmSize).toBe(24);

    // 無効ハンドルでの呼び出しが LN_ERROR_INVALID_HANDLE (-4) を返す (ブラウザから呼び出せている)
    expect(result.profilerExport.invalidRc).toBe(-4);
});

test("getProfiler() が WASM (WebGPU) 経路で drawCallCount / fps / lastFrameTimeMs / frameCount を返す", () => {
    test.skip(
        SKIP_INITIALIZE_WHEN_NO_WEBGPU && !result.webgpuAvailable,
        "WebGPU アダプタが利用できない環境のため skip (SKIP_INITIALIZE_WHEN_NO_WEBGPU=true)");

    expect(result.profiler.attempted, "profiler scenario not attempted").toBe(true);
    expect(result.profiler.error ?? null, "profiler error").toBeNull();
    expect(result.profiler.ok).toBe(true);

    // LNGraphicsProfiler の全項目が公開されている
    expect(result.profiler.keys).toEqual(
        ["drawCallCount", "fps", "frameCount", "lastFrameTimeMs", "materialCacheCount", "shaderPassCount"]);

    const { one, many } = result.profiler;

    // スプライトを 1 枚描いたフレームでは 1 回以上のドローコールが記録される
    expect(Number.isInteger(one.drawCallCount)).toBe(true);
    expect(one.drawCallCount).toBeGreaterThan(0);

    // endFrame を完了するたびに frameCount が 1 ずつ増える
    // lastFrameTimeMs / fps は軽いフレームでは 0 になり得るため、フレームが処理されたことの確認には使わない
    expect(many.frameCount).toBe(one.frameCount + 1);
    expect(one.lastFrameTimeMs).toBeGreaterThanOrEqual(0);

    // 同一マテリアルのスプライト 16 枚がバッチングされ、ドローコールが枚数に比例して増えないこと
    expect(many.drawCallCount).toBeLessThan(16);
});

test("1 つの Shader から作った Material 群がシェーダモジュールを共有する (WebGPU)", () => {
    test.skip(
        SKIP_INITIALIZE_WHEN_NO_WEBGPU && !result.webgpuAvailable,
        "WebGPU アダプタが利用できない環境のため skip (SKIP_INITIALIZE_WHEN_NO_WEBGPU=true)");

    expect(result.sharedShader.attempted, "sharedShader scenario not attempted").toBe(true);
    expect(result.sharedShader.error ?? null, "sharedShader error").toBeNull();
    expect(result.sharedShader.ok).toBe(true);

    const { countAfterFirst, countAfterShared, countAfterStandalone } = result.sharedShader;

    // コンパイル済みシェーダのパスが構築されている (WGSL ターゲットが選ばれている)
    expect(countAfterFirst).toBeGreaterThan(0);

    // 同一 Shader から Material を 4 つ追加してもシェーダパスは増えない
    expect(countAfterShared).toBe(countAfterFirst);

    // 対照: Material.createFromCompiledShader は Material ごとに新規生成する
    expect(countAfterStandalone).toBeGreaterThan(countAfterShared);
});

test("デバイスロスト後、フレームループを回すだけで自動復旧して描画が再開できる", () => {
    test.skip(
        SKIP_INITIALIZE_WHEN_NO_WEBGPU && !result.webgpuAvailable,
        "WebGPU アダプタが利用できない環境のため skip (SKIP_INITIALIZE_WHEN_NO_WEBGPU=true)");

    expect(result.deviceLost.attempted, "deviceLost scenario not attempted").toBe(true);
    expect(result.deviceLost.error ?? null, "deviceLost error").toBeNull();
    expect(result.deviceLost.ok).toBe(true);
    // LNDebug_SimulateDeviceLost が成功している (LN_OK = 0)
    expect(result.deviceLost.simRc).toBe(0);
    // ロスト直後は少なくとも 1 フレームは null (復旧待ち) が観測される
    expect(result.deviceLost.nullFrames).toBeGreaterThan(0);
    // 有限フレーム内に自動復旧して FrameInfo が返る
    expect(result.deviceLost.recovered).toBe(true);
    // onDeviceRestored フックが一度だけ呼ばれる
    expect(result.deviceLost.restoredCount).toBe(1);
    // 復旧後も継続して描画できる
    expect(result.deviceLost.postFrames).toBeGreaterThan(0);
});

// TODO(#12): デバイスロスト復旧以外の描画結果の検証 (DrawSprite / DrawMesh / Capture など) は未対応
// headless での実描画が安定して確認できたら、RenderTarget への描画とピクセル読み戻しによる検証を追加したい

test("パーティクルの状態がネイティブと同じシードで一致する (決定論)", () => {
    expect(result.particles.attempted, "particles scenario not attempted").toBe(true);
    expect(result.particles.error ?? null, "particles error").toBeNull();
    expect(result.particles.particleCount).toBeGreaterThan(0);
    expect(result.particles.hash).toBe(PARTICLE_SAMPLE_NATIVE_HASH);
});
