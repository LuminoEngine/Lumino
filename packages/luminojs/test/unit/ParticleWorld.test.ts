import { beforeEach, describe, expect, it } from "vitest";
import { createFakeModule, type FakeModule } from "./fakeModule";
import { API, Runtime } from "../../src/Runtime";
import { Result } from "../../src/types";
import { ParticleEffectDesc, upgradeParticleEffect } from "../../src/ParticleEffect";
import {
    ParticleCommand,
    ParticleCommandWriter,
    ParticleHandleAllocator,
    ParticleInstanceFlags,
    ParticleWorld,
} from "../../src/ParticleWorld";

/** コマンドバッファを [op, ...u32 の中身] の列に読み戻します。 */
function decode(bytes: Uint8Array): number[][] {
    const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const out: number[][] = [];
    for (let pos = 0; pos < bytes.length;) {
        const op = v.getUint16(pos, true);
        const len = v.getUint16(pos + 2, true);
        const words = [op];
        for (let i = 0; i < len; i += 4) {
            words.push(v.getUint32(pos + 4 + i, true));
        }
        out.push(words);
        pos += 4 + len;
    }
    return out;
}

const f32 = (x: number) => new Uint32Array(new Float32Array([x]).buffer)[0];

describe("ParticleCommandWriter", () => {
    it("[u16 op][u16 バイト数][中身] を並べる", () => {
        const w = new ParticleCommandWriter();
        w.u32s(ParticleCommand.Spawn, 0x10002, 7, 42);
        w.instanceF32s(ParticleCommand.SetCapacityScale, 0x10002, 0.5);
        w.setCameraRect(1, 2, 3, 4);
        expect(decode(w.bytes)).toEqual([
            [ParticleCommand.Spawn, 0x10002, 7, 42],
            [ParticleCommand.SetCapacityScale, 0x10002, f32(0.5)],
            [ParticleCommand.SetCameraRect, f32(1), f32(2), f32(3), f32(4)],
        ]);
    });

    it("容量を超えたら広げる", () => {
        const w = new ParticleCommandWriter();
        for (let i = 0; i < 1000; i++) {
            w.u32s(ParticleCommand.Destroy, i);
        }
        expect(w.length).toBe(8000);
        expect(decode(w.bytes)[999]).toEqual([ParticleCommand.Destroy, 999]);
    });
});

describe("ParticleHandleAllocator", () => {
    it("世代は 1 以上で、返したインデックスを次の世代で使い回す", () => {
        const a = new ParticleHandleAllocator(2);
        const h0 = a.allocate();
        const h1 = a.allocate();
        expect(h0 & 0xffff).toBe(0);
        expect(h1 & 0xffff).toBe(1);
        expect(h0 >>> 16).toBeGreaterThanOrEqual(1);
        expect(a.allocate()).toBe(0); // 空きなし
        a.release(h0);
        a.release(h0); // 二重に返しても空きは 1 つ
        const h2 = a.allocate();
        expect(h2 & 0xffff).toBe(0);
        expect(h2).not.toBe(h0);
        expect(a.allocate()).toBe(0);
    });
});

describe("ParticleWorld", () => {
    let fake: FakeModule;
    let submits: number[][][];
    let calls: string[];
    let statePtr: number;
    let instancesPtr: number;

    beforeEach(() => {
        fake = createFakeModule();
        (Runtime as unknown as { module: unknown }).module = fake;
        submits = [];
        calls = [];
        statePtr = fake._malloc(12);
        instancesPtr = fake._malloc(12 * 4);
        fake.HEAPU32[(statePtr >> 2) + 2] = instancesPtr;

        const out = (ptr: number, value: number) => new DataView(fake.buffer).setUint32(ptr, value, true);
        API.LNParticleEffectDesc_CreateFromBinary = ((_d: number, _s: number, o: number) => { out(o, 0x20001); return Result.OK; }) as never;
        API.LNParticleWorld_Create = ((_s: number, o: number) => { out(o, 0x30001); return Result.OK; }) as never;
        API.LNParticleWorld_GetSharedState = ((_w: number, o: number) => { out(o, statePtr); return Result.OK; }) as never;
        API.LNParticleWorld_Submit = ((_w: number, ptr: number, size: number) => {
            calls.push("submit");
            submits.push(decode(fake.HEAPU8.slice(ptr, ptr + size)));
            return Result.OK;
        }) as never;
        API.LNParticleWorld_Update = (() => { calls.push("update"); return Result.OK; }) as never;
        API.LNObject_Release = (() => Result.OK) as never;
    });

    function makeDesc() {
        return ParticleEffectDesc.compile(upgradeParticleEffect({
            schemaVersion: 1,
            seed: 5,
            params: [{ name: "wind", type: "vec2" }],
            emitters: [
                { id: "a", capacity: 10, renderers: [{ type: "sprite", lit: true }] },
                { id: "b", capacity: 10, renderers: [{ type: "sprite" }] },
            ],
        }));
    }

    /** C++ が書く共有状態を真似ます。 */
    function writeState(index: number, handle: number, count: number, flags: number) {
        const base = (instancesPtr >> 2) + index * 3;
        fake.HEAPU32[base] = handle;
        fake.HEAPU32[base + 1] = count;
        fake.HEAPU32[base + 2] = flags;
    }

    it("1 フレームの FFI は Submit と Update の 2 回で、コマンドはまとめて送る", () => {
        const world = new ParticleWorld({ maxInstances: 4 });
        const desc = makeDesc();
        const fx = world.spawn(desc);
        fx.setEmitting(false, "b");
        fx.capacityScale = 0.6;
        fx.capacityScale = 0.6; // 同じ値は送らない
        fx.setParam("wind", [120, 0]);
        world.setCameraRect(0, 0, 100, 50);
        world.update(1 / 60);

        expect(calls).toEqual(["submit", "update"]);
        expect(submits[0]).toEqual([
            [ParticleCommand.Spawn, fx.handle, desc.handle, 5],
            [ParticleCommand.SetEmitting, fx.handle, 0b10, 0],
            [ParticleCommand.SetCapacityScale, fx.handle, f32(0.6)],
            [ParticleCommand.SetParam, fx.handle, 0, f32(120), 0, 0, 0],
            [ParticleCommand.SetCameraRect, 0, 0, f32(100), f32(50)],
        ]);

        // コマンドが無いフレームは Update だけ
        world.update(1 / 60);
        expect(calls).toEqual(["submit", "update", "update"]);
    });

    it("共有状態から粒の数を読み、自動で破棄されたインスタンスを片付ける", () => {
        const world = new ParticleWorld({ maxInstances: 4 });
        const fx = world.spawn(makeDesc());
        writeState(fx.handle & 0xffff, fx.handle, 12, ParticleInstanceFlags.Alive);
        world.update(1 / 60);
        expect(fx.particleCount).toBe(12);
        expect(fx.destroyed).toBe(false);

        fx.stop();
        writeState(fx.handle & 0xffff, fx.handle, 0, ParticleInstanceFlags.Destroyed);
        world.update(1 / 60);
        expect(fx.destroyed).toBe(true);
        // 片付けたインスタンスへの操作は送らない
        fx.capacityScale = 0.1;
        world.flush();
        expect(submits.at(-1)).toEqual([[ParticleCommand.Stop, fx.handle, 0]]);

        // インデックスは次の世代で使い回される
        const next = world.spawn(makeDesc());
        expect(next.handle & 0xffff).toBe(fx.handle & 0xffff);
        expect(next.handle).not.toBe(fx.handle);
    });

    it("別の世代の共有状態は読まない", () => {
        const world = new ParticleWorld({ maxInstances: 4 });
        const fx = world.spawn(makeDesc());
        writeState(fx.handle & 0xffff, fx.handle + 0x10000, 3, ParticleInstanceFlags.Destroyed);
        world.update(1 / 60);
        expect(fx.destroyed).toBe(false);
        expect(fx.particleCount).toBe(0);
    });

    it("照明の上書きを描画器ごとに解決する", () => {
        const world = new ParticleWorld();
        const fx = world.spawn(makeDesc());
        expect([fx.isRendererLit(0), fx.isRendererLit(1)]).toEqual([true, false]);
        fx.lit = "off";
        expect([fx.isRendererLit(0), fx.isRendererLit(1)]).toEqual([false, false]);
        fx.lit = "on";
        expect([fx.isRendererLit(0), fx.isRendererLit(1)]).toEqual([true, true]);
    });
});
