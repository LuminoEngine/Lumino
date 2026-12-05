import { describe, expect, it } from "vitest";
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import {
    compileParticleEffect,
    upgradeParticleEffect,
    PARTICLE_CURVE_SAMPLES,
    type IParticleEffect,
} from "../../src/ParticleEffect";

// TS と C++ で共有するフィクスチャ (C++ 側の LuminoCore/test/Test_Particle.cpp は .lnpe を読み込んで検証する)
const FIXTURE_DIR = fileURLToPath(new URL("../../../LuminoCore/test/assets/", import.meta.url));
const SAMPLE_JSON = FIXTURE_DIR + "particle-sample.json";

function loadSample(): IParticleEffect {
    return upgradeParticleEffect(JSON.parse(readFileSync(SAMPLE_JSON, "utf-8")));
}

function minimal(emitter: Record<string, unknown>): IParticleEffect {
    return upgradeParticleEffect({ schemaVersion: 1, emitters: [{ id: "e", capacity: 10, ...emitter }] });
}

// バイナリの先頭から読む (形式は ParticleEffect.ts の writeBinary を参照)
function header(binary: Uint8Array) {
    const v = new DataView(binary.buffer, binary.byteOffset, binary.byteLength);
    const paramCount = v.getUint32(8, true);
    let pos = 12 + paramCount * 16;
    const curveCount = v.getUint32(pos, true);
    pos += 4 + curveCount * (12 + PARTICLE_CURVE_SAMPLES * 4);
    const gradientCount = v.getUint32(pos, true);
    pos += 4 + gradientCount * PARTICLE_CURVE_SAMPLES * 16;
    return {
        magic: v.getUint32(0, true),
        version: v.getUint32(4, true),
        paramCount,
        curveCount,
        gradientCount,
        emitterCount: v.getUint32(pos, true),
        emitterOffset: pos + 4,
        view: v,
    };
}

describe("upgradeParticleEffect", () => {
    it("何度かけても結果が同じで、未知のプロパティを残す", () => {
        const src = { emitters: [{ id: "a", capacity: 1, futureModule: { x: 1 } }], weather: { layer: "stage" } };
        const once = upgradeParticleEffect(src);
        const twice = upgradeParticleEffect(once);
        expect(twice).toEqual(once);
        expect(once.schemaVersion).toBe(1);
        expect((once.emitters[0] as unknown as Record<string, unknown>).futureModule).toEqual({ x: 1 });
        expect(once.weather).toEqual({ layer: "stage" });
        // 入力は変更しない
        expect((src as Record<string, unknown>).schemaVersion).toBeUndefined();
    });

    it("新しすぎる schemaVersion は拒否する", () => {
        expect(() => upgradeParticleEffect({ schemaVersion: 99, emitters: [] })).toThrow();
    });
});

describe("compileParticleEffect", () => {
    it.each(["particle-sample", "particle-point"])("C++ と共有するフィクスチャ %s と同じバイナリになる", (name) => {
        const def = upgradeParticleEffect(JSON.parse(readFileSync(FIXTURE_DIR + name + ".json", "utf-8")));
        const compiled = compileParticleEffect(def);
        expect(compiled.warnings).toEqual([]);
        const binaryPath = FIXTURE_DIR + name + ".lnpe";
        if (process.env.LN_UPDATE_REFERENCES === "1" || !existsSync(binaryPath)) {
            writeFileSync(binaryPath, compiled.binary);
        }
        expect(Array.from(compiled.binary)).toEqual(Array.from(readFileSync(binaryPath)));
    });

    it("ヘッダ・パラメータ・描画器の情報を返す", () => {
        const compiled = compileParticleEffect(loadSample());
        const h = header(compiled.binary);
        expect(h.magic).toBe(0x45504e4c);
        expect(h.version).toBe(1);
        expect(h.paramCount).toBe(1);
        expect(h.emitterCount).toBe(2);
        // alphaOverLife / velocityOverLife の 2 本 / sizeOverLife
        expect(h.curveCount).toBe(4);
        // color の randomFromGradient / colorOverLife
        expect(h.gradientCount).toBe(2);
        expect(h.view.getUint32(h.emitterOffset, true)).toBe(90); // capacity

        expect(compiled.params.get("wind")).toEqual({ slot: 0, type: "vec2" });
        expect(compiled.emitters.get("splashes")).toBe(1);
        expect(compiled.seed).toBe(1);
        expect(compiled.prewarm).toBe(2);
        expect(compiled.renderers).toEqual([
            { emitterIndex: 0, emitterId: "drops", texture: "weathers/images/rain.png", blend: "normal", lit: false, filter: "nearest", order: 0 },
            { emitterIndex: 1, emitterId: "splashes", texture: undefined, blend: "add", lit: false, filter: "nearest", order: 0 },
        ]);
    });

    it("範囲の上下が逆の値を並べ直して警告する", () => {
        // 雨のプリセットの scale (min 0.7 / max 0.09) のような値
        const a = compileParticleEffect(minimal({ size: { range: [0.7, 0.09] } }));
        const b = compileParticleEffect(minimal({ size: { range: [0.09, 0.7] } }));
        expect(a.warnings.length).toBe(1);
        expect(a.warnings[0]).toContain("size.range");
        expect(Array.from(a.binary)).toEqual(Array.from(b.binary));
    });

    it("未知のプロパティは警告して無視する", () => {
        const a = compileParticleEffect(minimal({ noise: { strength: 1 }, spawn: { mode: "rate", rate: 5, jitter: 1 } }));
        const b = compileParticleEffect(minimal({ spawn: { mode: "rate", rate: 5 } }));
        expect(a.warnings).toEqual([
            'emitters[e]: ignoring unknown property "noise"',
            'emitters[e].spawn: ignoring unknown property "jitter"',
        ]);
        expect(Array.from(a.binary)).toEqual(Array.from(b.binary));
    });

    it("enabled: false のプロパティとエミッタは省略と同じになる", () => {
        const a = compileParticleEffect(minimal({ sway: { amplitude: 3, enabled: false }, lifetime: { const: 2, enabled: false } }));
        const b = compileParticleEffect(minimal({}));
        expect(Array.from(a.binary)).toEqual(Array.from(b.binary));

        const disabled = compileParticleEffect(upgradeParticleEffect({
            schemaVersion: 1,
            emitters: [{ id: "a", capacity: 1, enabled: false }, { id: "b", capacity: 1 }],
        }));
        expect(header(disabled.binary).emitterCount).toBe(1);
        expect(disabled.emitters.get("b")).toBe(0);
    });

    it("スカラーの rotation / angularVelocity は Z 軸だけを書いたものと同じになる", () => {
        const a = compileParticleEffect(minimal({ rotation: { range: [0, 90] }, angularVelocity: 45 }));
        const b = compileParticleEffect(minimal({ rotation: { z: { range: [0, 90] } }, angularVelocity: { z: 45 } }));
        expect(a.warnings).toEqual([]);
        expect(Array.from(a.binary)).toEqual(Array.from(b.binary));

        const disabled = compileParticleEffect(minimal({ rotation: { x: 30, enabled: false } }));
        expect(Array.from(disabled.binary)).toEqual(Array.from(compileParticleEffect(minimal({})).binary));
    });

    it("params に無いパラメータを参照すると警告する", () => {
        const c = compileParticleEffect(minimal({ forces: [{ type: "constant", addParam: "wind" }] }));
        expect(c.warnings[0]).toContain('"wind"');
    });

    it("カーブをキーの範囲で 64 点の LUT にする", () => {
        const c = compileParticleEffect(minimal({ alphaOverLife: { curve: { over: "age", keys: [[0.18, 1], [0, 0]] } } }));
        const h = header(c.binary);
        expect(h.curveCount).toBe(1);
        const base = 12 + h.paramCount * 16 + 4;
        expect(h.view.getUint32(base, true)).toBe(1);                     // over: age
        expect(h.view.getFloat32(base + 4, true)).toBe(0);                // t0 (キーは並べ直す)
        expect(h.view.getFloat32(base + 8, true)).toBeCloseTo(0.18, 6);   // t1
        expect(h.view.getFloat32(base + 12, true)).toBe(0);               // 先頭
        expect(h.view.getFloat32(base + 12 + 63 * 4, true)).toBe(1);      // 末尾
        expect(h.view.getFloat32(base + 12 + 21 * 4, true)).toBeCloseTo(21 / 63, 5);
    });
});
