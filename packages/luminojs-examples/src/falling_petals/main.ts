/**
 * Falling Petals サンプル
 *
 * rotation / angularVelocity を { x, y, z } で軸ごとに指定して、舞い落ちる花弁を表現するサンプル。
 *
 * 確認項目:
 *   - 花弁が X / Y 軸まわりにも回り、真横を向いた瞬間に細くなって裏返ること。
 *   - projection: perspective で、傾いた花弁の手前側の辺が大きく見えること。
 *   - クリックで Z 軸 (画面内) だけの回転に切り替えると、紙吹雪のような見た目になること。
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
    type IParticleEmitter,
    type ParticleInstance,
} from "luminojs";

const WINDOW_W = 1280;
const WINDOW_H = 720;

//------------------------------------------------------------------------------
// テクスチャ (アセットを使わずに生成する)
//------------------------------------------------------------------------------

/** 先端に切れ込みのある桜の花弁を作成します。(下が根元、上が先端) */
function makePetalTexture(): Texture {
    const w = 48, h = 64;
    const px = new Uint8Array(w * h * 4);
    for (let iy = 0; iy < h; iy++) {
        for (let ix = 0; ix < w; ix++) {
            // x は -0.5 - 0.5、y は根元 0 - 先端 1
            const x = (ix + 0.5) / w - 0.5;
            const y = 1 - (iy + 0.5) / h;
            const halfWidth = 0.46 * Math.sqrt(Math.sin(Math.PI * Math.min(1, y * 0.85)));
            // 輪郭と先端の V 字の切れ込みまでの距離 (正なら内側)
            const side = halfWidth - Math.abs(x);
            const notch = (0.84 + Math.abs(x) * 0.9) - y;
            const d = Math.min(side, notch, 1 - y) * w;
            const a = Math.min(1, Math.max(0, d));

            // 根元ほど濃いピンク
            const t = Math.min(1, y * 1.4);
            const i = (iy * w + ix) * 4;
            px[i] = Math.round(240 + 15 * t);
            px[i + 1] = Math.round(150 + 90 * t);
            px[i + 2] = Math.round(180 + 65 * t);
            px[i + 3] = Math.round(255 * a);
        }
    }
    return Texture.createFromPixels(px, w, h);
}

//------------------------------------------------------------------------------
// 定義 (Lumino の空間: Y-Up、角度は反時計回りが正)
//------------------------------------------------------------------------------

const PETALS: IParticleEmitter = {
    id: "petals",
    capacity: 400,
    spawn: { mode: "fill", maxPerSecond: 60 },
    shape: { type: "cameraRect", region: "+y", band: 1.0, margin: 64, zRange: [-1200, 300] },
    size: { range: [0.4, 0.7] },
    velocity: { x: { range: [20, 60] }, y: { range: [-110, -60] } },
    sway: { axis: "x", wave: "sin", amplitude: { range: [20, 50] }, period: { range: [2, 4] } },
    // 初期姿勢をランダムにし、軸ごとの角速度を変えると、見かけの回転軸が粒ごとに揺らぐ
    rotation: { x: { range: [0, 360] }, y: { range: [0, 360] }, z: { range: [0, 360] } },
    angularVelocity: { x: { range: [90, 360] }, y: { range: [30, 180] }, z: { range: [-180, 180] } },
    alphaOverLife: { curve: { over: "age", keys: [[0, 0], [0.5, 1]] } },
    kill: { outsideCamera: { edges: ["-y", "+x", "-x"], margin: 64 } },
    renderers: [{ type: "sprite", texture: "petal", filter: "linear", projection: { type: "perspective", focalLength: 600 } }],
};

/** 3 軸で回す花弁 */
const PETALS_3D: IParticleEffect = { schemaVersion: 1, seed: 7, prewarm: 10, emitters: [PETALS] };

/** 比較用の、Z 軸 (画面内) だけで回す花弁 */
const PETALS_2D: IParticleEffect = {
    schemaVersion: 1,
    seed: 7,
    prewarm: 10,
    emitters: [{ ...PETALS, rotation: { range: [0, 360] }, angularVelocity: { range: [-180, 180] } }],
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

    const texture = makePetalTexture();

    const camera = Camera.create();
    camera.setOrthographic2D(WINDOW_W, WINDOW_H, -1000.0, 1000.0);
    // 粒の空間 (Y-Up) -> 2D カメラの空間 (Y-Down)
    const toScreen = Matrix4x4.makeScale(1, -1, -1);

    const world = new ParticleWorld({ maxParticles: 1000, maxInstances: 4 });
    // カメラ矩形は粒の空間で渡す (x, y は左下)
    world.setCameraRect(0, -WINDOW_H, WINDOW_W, WINDOW_H);

    /** 定義を compile し、Material を用意してインスタンスを作成します。 */
    function spawn(def: IParticleEffect) {
        const desc = ParticleEffectDesc.compile(upgradeParticleEffect(def));
        const materials = desc.renderers.map((r, i) => {
            desc.setTexture(i, texture);
            const m = Material.createUnlit();
            m.setMainTexture(texture);
            m.setBlendMode(BlendMode.Alpha);
            // 裏返った花弁も描く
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

    const modes: { name: string; fx: ParticleInstance; materials: Material[] }[] = [
        { name: "3D tumble (x, y, z)", ...spawn(PETALS_3D) },
        { name: "2D spin (z only)", ...spawn(PETALS_2D) },
    ];
    let current = 0;
    canvas.addEventListener("click", () => {
        current = (current + 1) % modes.length;
    });

    let last = performance.now();

    function render(now: number) {
        const dt = Math.min(0.1, (now - last) / 1000);
        last = now;

        world.update(dt);

        const frameInfo = context.beginFrame();
        if (!frameInfo) {
            requestAnimationFrame(render);
            return;
        }
        const { renderer } = frameInfo;
        renderer.beginRenderPass(context, {
            colorAttachments: [{ clearColor: [0.10, 0.12, 0.20, 1.0], loadOp: LoadOp.Clear }],
        }, camera);

        const mode = modes[current];
        mode.materials.forEach((m, i) => renderer.drawParticles(m, mode.fx, i, 0, toScreen));

        renderer.endRenderPass();
        context.endFrame();

        stats.textContent = `${mode.name}: ${mode.fx.particleCount} particles (click to switch)`;

        requestAnimationFrame(render);
    }
    requestAnimationFrame(render);
}

main();
