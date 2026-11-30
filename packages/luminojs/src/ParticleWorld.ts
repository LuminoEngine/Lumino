import { LuminoObject } from "./LuminoObject";
import { API, Runtime } from "./Runtime";
import { Logger } from "./Logger";
import { parseParticleColor, type ParticleColor, type ParticleEffectDesc } from "./ParticleEffect";
import { SIZEOF_PARTICLE_WORLD_SETTINGS } from "./types";

//------------------------------------------------------------------------------
// コマンドバッファ (C の LNParticleCommand と対応させること)
//------------------------------------------------------------------------------

export const ParticleCommand = {
    Spawn: 1,
    Destroy: 2,
    SetEmitting: 3,
    Stop: 4,
    SetPaused: 5,
    SetTimeScale: 6,
    SetCapacityScale: 7,
    SetRateScale: 8,
    SetTint: 9,
    SetParam: 10,
    SetTransform: 11,
    SetCameraRect: 12,
    Prewarm: 13,
    Emit: 14,
} as const;

/** LNParticleInstanceFlags */
export const ParticleInstanceFlags = {
    Alive: 0x1,
    Finished: 0x2,
    Destroyed: 0x4,
    SpawnFailed: 0x8,
} as const;

/**
 * `[u16 op][u16 バイト数][中身]` を並べたコマンドバッファを書きためます。(リトルエンディアン)
 * 中身はすべて 4 バイトの u32 / f32 です。
 */
export class ParticleCommandWriter {
    private _buf = new ArrayBuffer(1024);
    private _view = new DataView(this._buf);
    private _pos = 0;

    /** 書きためたバイト数 */
    get length(): number {
        return this._pos;
    }

    /** 書きためた内容 (次の書き込みで変わりうる) */
    get bytes(): Uint8Array {
        return new Uint8Array(this._buf, 0, this._pos);
    }

    clear(): void {
        this._pos = 0;
    }

    /** 中身が u32 だけのコマンドを書き込みます。 */
    u32s(op: number, ...values: number[]): void {
        this._begin(op, values.length);
        for (const v of values) {
            this._u32(v);
        }
    }

    /** instance の後ろに f32 が続くコマンドを書き込みます。 */
    instanceF32s(op: number, instance: number, ...values: number[]): void {
        this._begin(op, 1 + values.length);
        this._u32(instance);
        for (const v of values) {
            this._f32(v);
        }
    }

    setParam(instance: number, slot: number, value: [number, number, number, number]): void {
        this._begin(ParticleCommand.SetParam, 6);
        this._u32(instance);
        this._u32(slot);
        for (const v of value) {
            this._f32(v);
        }
    }

    setCameraRect(x: number, y: number, width: number, height: number): void {
        this._begin(ParticleCommand.SetCameraRect, 4);
        this._f32(x);
        this._f32(y);
        this._f32(width);
        this._f32(height);
    }

    private _begin(op: number, words: number): void {
        const size = 4 + words * 4;
        if (this._pos + size > this._buf.byteLength) {
            let cap = this._buf.byteLength * 2;
            while (cap < this._pos + size) {
                cap *= 2;
            }
            const next = new ArrayBuffer(cap);
            new Uint8Array(next).set(new Uint8Array(this._buf, 0, this._pos));
            this._buf = next;
            this._view = new DataView(next);
        }
        this._view.setUint16(this._pos, op, true);
        this._view.setUint16(this._pos + 2, words * 4, true);
        this._pos += 4;
    }

    private _u32(v: number): void {
        this._view.setUint32(this._pos, v >>> 0, true);
        this._pos += 4;
    }

    private _f32(v: number): void {
        this._view.setFloat32(this._pos, v, true);
        this._pos += 4;
    }
}

//------------------------------------------------------------------------------
// インスタンスのハンドル
//------------------------------------------------------------------------------

/**
 * インスタンスのハンドル (下位 16bit がインデックス、上位 16bit が 1 以上の世代) を採番します。
 * C++ の戻り値を待たずに済むよう、ハンドルは TS 側で決めます。
 */
export class ParticleHandleAllocator {
    private readonly _free: number[] = [];
    private readonly _generations: Uint16Array;

    constructor(readonly capacity: number) {
        this._generations = new Uint16Array(capacity);
        for (let i = capacity - 1; i >= 0; i--) {
            this._free.push(i);
        }
    }

    /** ハンドルを採番します。(空きが無ければ 0) */
    allocate(): number {
        const index = this._free.pop();
        if (index === undefined) return 0;
        let gen = (this._generations[index] + 1) & 0xffff;
        if (gen === 0) {
            gen = 1;
        }
        this._generations[index] = gen;
        return ((gen << 16) | index) >>> 0;
    }

    release(handle: number): void {
        const index = handle & 0xffff;
        if (this._generations[index] === handle >>> 16) {
            // 同じハンドルを二度返さないよう、世代を進めてから空きに戻す
            this._generations[index] = (this._generations[index] + 1) & 0xffff || 1;
            this._free.push(index);
        }
    }
}

//------------------------------------------------------------------------------
// ParticleInstance
//------------------------------------------------------------------------------

/** 照明の上書き (definition は定義の描画器の lit に従う) */
export type ParticleLitMode = "definition" | "on" | "off";

/**
 * 再生中のエフェクト 1 つです。
 * 操作はすべてワールドのコマンドバッファに書きため、`world.flush()` でまとめて送ります。
 * 粒の数や終了したかは、C++ が書いた共有状態を `world.update()` のときに読みます。(1 フレーム遅れ)
 */
export class ParticleInstance {
    private _destroyed = false;
    private _particleCount = 0;
    private _flags = 0;
    private _capacityScale = 1;
    private _rateScale = 1;
    private _timeScale = 1;
    private _paused = false;
    private _tint: [number, number, number, number] = [1, 1, 1, 1];

    /** 照明の上書き (C++ には送らず、描画時に Material を選ぶのに使う) */
    lit: ParticleLitMode = "definition";

    /** @internal */
    constructor(readonly world: ParticleWorld, readonly desc: ParticleEffectDesc, readonly handle: number) {}

    private get _cmd(): ParticleCommandWriter {
        return this.world._commands;
    }

    /** 破棄済み (destroy した、Stop のあと粒がなくなった、生成に失敗した) かどうかを取得します。 */
    get destroyed(): boolean {
        return this._destroyed;
    }

    /** 生きている粒の数を取得します。(1 フレーム遅れ) */
    get particleCount(): number {
        return this._particleCount;
    }

    /**
     * 放出も粒も終わったかどうかを取得します。(mode: none の有限回のバーストだけのエフェクト)
     * 片付けるかは呼び出し側が決めます。
     */
    get finished(): boolean {
        return (this._flags & ParticleInstanceFlags.Finished) !== 0;
    }

    /**
     * 放出を ON/OFF します。(emitter を省略するとすべてのエミッタ)
     * 出ている粒は寿命まで残ります。
     */
    setEmitting(on: boolean, emitter?: string | number): void {
        if (this._destroyed) return;
        const mask = emitter === undefined ? 0xffffffff : 1 << this._emitterIndex(emitter);
        this._cmd.u32s(ParticleCommand.SetEmitting, this.handle, mask >>> 0, on ? 1 : 0);
    }

    /**
     * 実効の上限の倍率 (実効の上限 = floor(capacity * 倍率))
     * 下げても、すでにある粒は消えません。1 より大きい値は 1 とみなされます。
     */
    get capacityScale(): number { return this._capacityScale; }
    set capacityScale(v: number) {
        if (this._destroyed || v === this._capacityScale) return;
        this._capacityScale = v;
        this._cmd.instanceF32s(ParticleCommand.SetCapacityScale, this.handle, v);
    }

    /** spawn.rate に掛ける倍率 (fill には効かない) */
    get rateScale(): number { return this._rateScale; }
    set rateScale(v: number) {
        if (this._destroyed || v === this._rateScale) return;
        this._rateScale = v;
        this._cmd.instanceF32s(ParticleCommand.SetRateScale, this.handle, v);
    }

    get timeScale(): number { return this._timeScale; }
    set timeScale(v: number) {
        if (this._destroyed || v === this._timeScale) return;
        this._timeScale = v;
        this._cmd.instanceF32s(ParticleCommand.SetTimeScale, this.handle, v);
    }

    get paused(): boolean { return this._paused; }
    set paused(v: boolean) {
        if (this._destroyed || v === this._paused) return;
        this._paused = v;
        this._cmd.u32s(ParticleCommand.SetPaused, this.handle, v ? 1 : 0);
    }

    /** 開始色に掛ける色 */
    get tint(): readonly [number, number, number, number] { return this._tint; }
    set tint(v: readonly number[]) {
        if (this._destroyed) return;
        this._tint = [v[0], v[1], v[2], v[3] ?? 1];
        this._cmd.instanceF32s(ParticleCommand.SetTint, this.handle, ...this._tint);
    }

    /** 定義の params で宣言した公開パラメータを設定します。(color 型は色の文字列も受け付ける) */
    setParam(name: string, value: number | readonly number[] | ParticleColor): void {
        if (this._destroyed) return;
        const p = this.desc.compiled.params.get(name);
        if (!p) {
            Logger.warning(`ParticleInstance.setParam: parameter "${name}" is not in the definition`);
            return;
        }
        let v: number[];
        if (typeof value === "number") {
            v = [value];
        } else if (typeof value === "string") {
            v = parseParticleColor(value) ?? [1, 1, 1, 1];
        } else {
            v = [...value];
        }
        this._cmd.setParam(this.handle, p.slot, [v[0] ?? 0, v[1] ?? 0, v[2] ?? 0, v[3] ?? 0]);
    }

    /** エミッタの位置、回転 (クォータニオン)、拡大を設定します。 */
    setTransform(
        position: readonly number[],
        rotation: readonly number[] = [0, 0, 0, 1],
        scale: readonly number[] = [1, 1, 1],
    ): void {
        if (this._destroyed) return;
        this._cmd.instanceF32s(
            ParticleCommand.SetTransform, this.handle,
            position[0], position[1], position[2] ?? 0,
            rotation[0], rotation[1], rotation[2], rotation[3],
            scale[0], scale[1], scale[2] ?? 1);
    }

    /** 描画せずに指定秒数ぶん先に進めます。(省略すると定義の prewarm) */
    prewarm(seconds = this.desc.compiled.prewarm): void {
        if (this._destroyed || !(seconds > 0)) return;
        this._cmd.instanceF32s(ParticleCommand.Prewarm, this.handle, seconds);
    }

    /** 放出の設定によらず、次のステップで count 個を放出します。 */
    emit(emitter: string | number, count: number): void {
        if (this._destroyed) return;
        this._cmd.u32s(ParticleCommand.Emit, this.handle, this._emitterIndex(emitter), Math.max(0, Math.floor(count)));
    }

    /**
     * 停止します。粒がなくなったら自動で破棄されます。
     * emitting は粒を寿命まで残し、clear はすぐ消します。
     */
    stop(mode: "emitting" | "clear" = "emitting"): void {
        if (this._destroyed) return;
        this._cmd.u32s(ParticleCommand.Stop, this.handle, mode === "clear" ? 1 : 0);
    }

    /** 即時に破棄します。 */
    destroy(): void {
        if (this._destroyed) return;
        this._cmd.u32s(ParticleCommand.Destroy, this.handle);
        this.world._release(this);
    }

    /** 描画器 rendererIndex を照明ありで描くかどうかを返します。(`lit` と定義の lit から決まる) */
    isRendererLit(rendererIndex: number): boolean {
        if (this.lit === "on") return true;
        if (this.lit === "off") return false;
        return this.desc.renderers[rendererIndex]?.lit ?? false;
    }

    /** @internal 共有状態を反映します。(破棄されていたら true) */
    _sync(state: Uint32Array, base: number): boolean {
        if (state[base] !== this.handle) return false; // まだ Submit していない
        this._particleCount = state[base + 1];
        this._flags = state[base + 2];
        if (this._flags & ParticleInstanceFlags.SpawnFailed) {
            Logger.warning("ParticleWorld: failed to create an instance because the particle pool is exhausted (increase maxParticles)");
        }
        return (this._flags & (ParticleInstanceFlags.Destroyed | ParticleInstanceFlags.SpawnFailed)) !== 0;
    }

    /** @internal */
    _markDestroyed(): void {
        this._destroyed = true;
        this._particleCount = 0;
    }

    private _emitterIndex(emitter: string | number): number {
        if (typeof emitter === "number") return emitter;
        const index = this.desc.compiled.emitters.get(emitter);
        if (index === undefined) throw new Error(`ParticleInstance: emitter "${emitter}" is not in the definition`);
        return index;
    }
}

//------------------------------------------------------------------------------
// ParticleWorld
//------------------------------------------------------------------------------

export interface ParticleWorldSettings {
    /** ワールド全体で確保できる粒の数 (エミッタの capacity の合計, 既定 20000) */
    maxParticles?: number;
    /** 同時に存在できるインスタンスの数 (既定 256) */
    maxInstances?: number;
    /** 固定ステップの周波数 (Hz, 既定 60) */
    stepHz?: number;
}

/**
 * パーティクルのワールドです。(C++ 側の LNParticleWorld)
 * シーンや座標空間ごとに 1 つ持ちます。
 *
 * 1 フレームの FFI は `update()` の 2 回と、描画器ごとの `Renderer.drawParticles()` だけです。(粒の数によらない)
 */
export class ParticleWorld extends LuminoObject {
    /** @internal */
    readonly _commands = new ParticleCommandWriter();
    private readonly _handles: ParticleHandleAllocator;
    private readonly _live = new Map<number, ParticleInstance>();
    private _instancesPtr = 0;
    private _wasmCommandPtr = 0;
    private _wasmCommandCapacity = 0;

    constructor(settings: ParticleWorldSettings = {}) {
        super();
        const maxInstances = settings.maxInstances ?? 256;
        this._handles = new ParticleHandleAllocator(maxInstances);

        const m = Runtime.module;
        const ptr = m._malloc(SIZEOF_PARTICLE_WORLD_SETTINGS);
        try {
            const view = new DataView(m.HEAPU8.buffer, ptr, SIZEOF_PARTICLE_WORLD_SETTINGS);
            view.setUint32(0, settings.maxParticles ?? 20000, true);
            view.setUint32(4, maxInstances, true);
            view.setFloat32(8, settings.stepHz ?? 60, true);
            const handle = Runtime.safeCallWithReturnHandle((out) =>
                (API.LNParticleWorld_Create as (s: number, o: number) => number)(ptr, out));
            this._setHandle(handle, true);
        } finally {
            m._free(ptr);
        }

        // 共有状態の instances の指す先はワールドが生きている間動かないので、ここで 1 回だけ読む
        const statePtr = Runtime.safeCallWithReturnHandle((out) =>
            (API.LNParticleWorld_GetSharedState as (w: number, o: number) => number)(this._handle, out));
        this._instancesPtr = Runtime.module.HEAPU32[(statePtr >> 2) + 2];
    }

    /** エフェクトを生成して再生します。(インスタンスが足りないと例外) */
    spawn(desc: ParticleEffectDesc, options: { seed?: number } = {}): ParticleInstance {
        const handle = this._handles.allocate();
        if (handle === 0) throw new Error("ParticleWorld.spawn: reached the instance limit (maxInstances)");
        const seed = options.seed ?? desc.compiled.seed;
        this._commands.u32s(ParticleCommand.Spawn, handle, desc.handle, seed >>> 0);
        const inst = new ParticleInstance(this, desc, handle);
        this._live.set(handle, inst);
        return inst;
    }

    /** カメラ矩形 (x, y は左下) を設定します。(shape: cameraRect と kill.outsideCamera が使う) */
    setCameraRect(x: number, y: number, width: number, height: number): void {
        this._commands.setCameraRect(x, y, width, height);
    }

    /** たまったコマンドを C++ に送ります。(FFI 1 回, 無ければ何もしない) */
    flush(): void {
        const size = this._commands.length;
        if (size === 0) return;
        const m = Runtime.module;
        if (size > this._wasmCommandCapacity) {
            if (this._wasmCommandPtr) {
                m._free(this._wasmCommandPtr);
            }
            this._wasmCommandCapacity = Math.max(1024, size * 2);
            this._wasmCommandPtr = m._malloc(this._wasmCommandCapacity);
        }
        // ponytail: JS 側にためてから 1 回だけコピーする (WASM のヒープへ直接書くと、メモリの成長でビューが無効になる)
        m.HEAPU8.set(this._commands.bytes, this._wasmCommandPtr);
        this._commands.clear();
        Runtime.safeCall(() =>
            (API.LNParticleWorld_Submit as (w: number, c: number, s: number) => number)(
                this._handle, this._wasmCommandPtr, size));
        this._syncState();
    }

    /** たまったコマンドを送ってから、経過秒数だけ進めます。(FFI 2 回) */
    update(elapsedSeconds: number): void {
        this.flush();
        Runtime.safeCall(() =>
            (API.LNParticleWorld_Update as (w: number, dt: number) => number)(this._handle, elapsedSeconds));
        this._syncState();
    }

    /** インスタンスの状態のハッシュを取得します。(同じシードで動かした結果の一致を確かめる用) */
    getStateHash(instance: ParticleInstance): number {
        return Runtime.safeCallWithReturnHandle((out) =>
            (API.LNParticleWorld_GetStateHash as (w: number, i: number, o: number) => number)(
                this._handle, instance.handle, out));
    }

    override dispose(): void {
        for (const inst of this._live.values()) {
            inst._markDestroyed();
        }
        this._live.clear();
        if (this._wasmCommandPtr) {
            Runtime.module._free(this._wasmCommandPtr);
            this._wasmCommandPtr = 0;
        }
        super.dispose();
    }

    /** @internal */
    _release(inst: ParticleInstance): void {
        inst._markDestroyed();
        this._live.delete(inst.handle);
        this._handles.release(inst.handle);
    }

    private _syncState(): void {
        const heap = Runtime.module.HEAPU32;
        const base = this._instancesPtr >> 2;
        for (const inst of this._live.values()) {
            if (inst._sync(heap, base + (inst.handle & 0xffff) * 3)) {
                this._release(inst);
            }
        }
    }
}
