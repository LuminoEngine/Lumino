/**
 * Particles サンプル
 *
 * ParticleEffectDesc / ParticleWorld / Renderer.drawParticles による雨、雪、光の粒の動作確認サンプル。
 *
 * 確認項目:
 *   - 雨: spawn.fill + shape.cameraRect + kill.outsideCamera で、画面の密度が一定に保たれること。
 *         公開パラメータ wind (setParam) で、雨の向きが時間とともに左右へ揺れること。
 *         align: velocity + stretch で、粒が進行方向に伸びること。
 *   - 雪: projection: perspective で、遠い粒ほど小さく遅く見えること。sway (sin) で左右に揺れること。
 *   - 光の粒: simulationSpace: local のエミッタが円を描いて動き、加算合成の粒が尾を引くこと。
 *   - 1 フレームの FFI が update の 2 回 + 描画器の数で、粒の数によらないこと (画面左上に表示)。
 *
 * 粒の空間は Y-Up なので、Y-Down の 2D カメラで描くときは y と z を反転する行列を transform に渡す。
 */
import {
    Runtime,
    GraphicsContext,
    LoadOp,
    Texture,
    Material,
    Camera,
    Matrix4x4,
    BlendMode,
    CullMode,
    TextureFilterMode,
    TextureAddressMode,
    ParticleEffectDesc,
    ParticleWorld,
    upgradeParticleEffect,
    type IParticleEffect,
    type ParticleInstance,
} from "luminojs";

const WINDOW_W = 1280;
const WINDOW_H = 720;

//------------------------------------------------------------------------------
// テクスチャ (アセットを使わずに生成する)
//------------------------------------------------------------------------------

/** 縦長の雨の筋を作成します。(上が透明で下ほど不透明) */
function makeStreakTexture(): Texture {
    const w = 4, h = 32;
    const px = new Uint8Array(w * h * 4);
    for (let y = 0; y < h; y++) {
        for (let x = 0; x < w; x++) {
            const i = (y * w + x) * 4;
            const edge = x === 0 || x === w - 1 ? 0.4 : 1.0;
            px[i] = 200; px[i + 1] = 220; px[i + 2] = 255;
            px[i + 3] = Math.round(255 * (y / (h - 1)) * edge);
        }
    }
    return Texture.createFromPixels(px, w, h);
}

/** 中心が明るく縁が透明な丸を作成します。 */
function makeDotTexture(): Texture {
    const s = 32;
    const px = new Uint8Array(s * s * 4);
    for (let y = 0; y < s; y++) {
        for (let x = 0; x < s; x++) {
            const dx = (x + 0.5) / s * 2 - 1;
            const dy = (y + 0.5) / s * 2 - 1;
            const a = Math.max(0, 1 - Math.sqrt(dx * dx + dy * dy));
            const i = (y * s + x) * 4;
            px[i] = px[i + 1] = px[i + 2] = 255;
            px[i + 3] = Math.round(255 * a * a);
        }
    }
    return Texture.createFromPixels(px, s, s);
}

//------------------------------------------------------------------------------
// 定義 (Lumino の空間: Y-Up、角度は反時計回りが正)
//------------------------------------------------------------------------------

const RAIN: IParticleEffect = {
    schemaVersion: 1,
    seed: 1,
    prewarm: 2,
    params: [{ name: "wind", type: "vec2", default: [0, 0] }],
    emitters: [
        {
            id: "drops",
            capacity: 400,
            spawn: { mode: "fill" },
            shape: { type: "cameraRect", region: "+y", band: 1.0, margin: 64 },
            size: { range: [0.8, 1.2], source: "base" },
            velocity: { x: { const: 0 }, y: { range: [-1100, -800], source: "base" } },
            forces: [{ type: "constant", accel: [0, 0], addParam: "wind" }],
            alphaOverLife: { curve: { over: "age", keys: [[0, 0], [0.18, 0.7]] } },
            kill: { outsideCamera: { edges: ["-y", "+x", "-x"], margin: 64 } },
            renderers: [{ type: "sprite", texture: "streak", blend: "normal", align: "velocity", stretch: { lengthScale: 1, speedScale: 0.02 } }],
        },
    ],
};

const SNOW: IParticleEffect = {
    schemaVersion: 1,
    seed: 2,
    prewarm: 8,
    emitters: [
        {
            id: "flakes",
            capacity: 600,
            spawn: { mode: "fill", maxPerSecond: 200 },
            shape: { type: "cameraRect", region: "+y", band: 1.0, margin: 32, zRange: [-1500, 200] },
            size: { range: [0.2, 0.5] },
            velocity: { y: { range: [-90, -50] } },
            sway: { axis: "x", wave: "sin", amplitude: { range: [10, 30] }, period: { range: [2, 4] } },
            alphaOverLife: { curve: { over: "age", keys: [[0, 0], [1, 0.9]] } },
            kill: { outsideCamera: { edges: ["-y"], margin: 32 } },
            renderers: [{ type: "sprite", texture: "dot", blend: "normal", projection: { type: "perspective", focalLength: 600 } }],
        },
    ],
};

const SPARKLES: IParticleEffect = {
    schemaVersion: 1,
    seed: 3,
    emitters: [
        {
            id: "sparkles",
            capacity: 300,
            simulationSpace: "world",
            spawn: { mode: "rate", rate: 150 },
            shape: { type: "circle", radius: 12 },
            lifetime: { range: [0.6, 1.4] },
            size: { range: [0.3, 0.8] },
            velocity: { x: { range: [-40, 40] }, y: { range: [-40, 40] } },
            forces: [{ type: "random", accel: { range: [[-300, -300], [300, 300]] } }],
            limitSpeed: { max: { const: 120 }, dampen: 0.5 },
            sizeOverLife: { curve: { keys: [[0, 0.2], [0.2, 1], [1, 0]] } },
            colorOverLife: { gradient: { keys: [[0, "#fff4c0"], [0.5, "#ffb040"], [1, "#ff402000"]] } },
            renderers: [{ type: "sprite", texture: "dot", blend: "add" }],
        },
    ],
};

//------------------------------------------------------------------------------
// main
//------------------------------------------------------------------------------

async function main() {
    const canvas = document.getElementById("my_canvas") as HTMLCanvasElement;
    canvas.width = WINDOW_W;
    canvas.height = WINDOW_H;
    const stats = document.getElementById("stats") as HTMLDivElement;

    await Runtime.initialize({
        wasmPath: new URL("../../../luminojs/lib/LuminoC.wasm", import.meta.url).href,
    });
    const context = await GraphicsContext.createFromCanvas("#my_canvas");

    const textures: Record<string, Texture> = { streak: makeStreakTexture(), dot: makeDotTexture() };

    const camera = Camera.create();
    camera.setOrthographic2D(WINDOW_W, WINDOW_H, -1000.0, 1000.0);
    // 粒の空間 (Y-Up) -> 2D カメラの空間 (Y-Down)
    const toScreen = Matrix4x4.makeScale(1, -1, -1);

    const world = new ParticleWorld({ maxParticles: 4000, maxInstances: 16 });
    // カメラ矩形は粒の空間で渡す (x, y は左下)
    // 画面の (0, 0) - (W, H) は y が 0 から -H
    world.setCameraRect(0, -WINDOW_H, WINDOW_W, WINDOW_H);

    /** 定義を compile し、描画器ごとに Material を用意してインスタンスを作成します。 */
    function spawn(def: IParticleEffect) {
        const desc = ParticleEffectDesc.compile(upgradeParticleEffect(def));
        const materials = desc.renderers.map((r, i) => {
            const texture = textures[r.texture ?? "dot"];
            desc.setTexture(i, texture);
            const m = Material.createUnlit();
            m.setMainTexture(texture);
            // 定義の normal は半透明の重ね合わせで、BlendMode.Normal は不透明なので Alpha を使う
            m.setBlendMode(r.blend === "add" ? BlendMode.Add : r.blend === "multiply" ? BlendMode.Multiply : BlendMode.Alpha);
            m.setCullMode(CullMode.None);
            m.setDepthTestEnabled(false);
            m.setDepthWriteEnabled(false);
            m.setSamplerState(
                r.filter === "linear" ? TextureFilterMode.Linear : TextureFilterMode.Nearest,
                TextureAddressMode.ClampToEdge);
            return m;
        });
        const fx = world.spawn(desc);
        fx.prewarm();
        return { fx, materials };
    }

    const effects: { fx: ParticleInstance; materials: Material[] }[] = [spawn(SNOW), spawn(RAIN), spawn(SPARKLES)];
    const rain = effects[1].fx;
    const sparkles = effects[2].fx;

    let last = performance.now();
    let time = 0;

    function render(now: number) {
        const dt = Math.min(0.1, (now - last) / 1000);
        last = now;
        time += dt;

        // 風を左右に揺らす (公開パラメータ)
        // 光の粒のエミッタは円を描いて動かす
        rain.setParam("wind", [Math.sin(time * 0.5) * 600, 0]);
        sparkles.setTransform([WINDOW_W * 0.5 + Math.cos(time * 1.5) * 250, -WINDOW_H * 0.5 + Math.sin(time * 1.5) * 150, 0]);

        world.update(dt); // FFI 2 回 (Submit + Update)

        const frameInfo = context.beginFrame();
        if (!frameInfo) {
            requestAnimationFrame(render);
            return;
        }
        const { renderer } = frameInfo;
        renderer.beginRenderPass(context, {
            colorAttachments: [{ clearColor: [0.05, 0.06, 0.10, 1.0], loadOp: LoadOp.Clear }],
        }, camera);

        let drawCalls = 0;
        for (const { fx, materials } of effects) {
            materials.forEach((m, i) => {
                renderer.drawParticles(m, fx, i, 0, toScreen); // 描画器 1 つにつき FFI 1 回
                drawCalls++;
            });
        }

        renderer.endRenderPass();
        context.endFrame();

        const counts = effects.map((e) => e.fx.particleCount);
        stats.textContent =
            `snow ${counts[0]} / rain ${counts[1]} / sparkles ${counts[2]} particles, ` +
            `FFI per frame: 2 + ${drawCalls}, draw calls: ${context.getProfiler().drawCallCount}`;

        requestAnimationFrame(render);
    }
    requestAnimationFrame(render);
}

main();
