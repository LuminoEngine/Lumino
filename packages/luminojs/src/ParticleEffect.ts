import { LuminoObject } from "./LuminoObject";
import { API, Runtime } from "./Runtime";
import { Logger } from "./Logger";
import type { Texture } from "./Texture";

//------------------------------------------------------------------------------
// 定義の型 (JSON)
//
// エフェクト 1 つを JSON 1 つで表し、Effect -> emitters[] の 2 階層にする
// 座標系は Y-Up の右手系、角度は度で反時計回りが正、距離は px、時間は秒
// 方向を名前で指す設定は "+x" / "-x" / "+y" / "-y" と軸と符号で書く
// 各プロパティは `"enabled": false` で無効にでき、省略したプロパティは使わない
//------------------------------------------------------------------------------

/** ベクトル (2 要素でも 3 要素でも書けて、省いた z は 0) */
export type ParticleVec = [number, number] | [number, number, number];

/** 色 (`"#rrggbb"` / `"#rrggbbaa"`、または 0 - 1 の [r, g, b, a?]) */
export type ParticleColor = string | [number, number, number] | [number, number, number, number];

/** 基準の乱数の使い方 (base を指定したプロパティ同士は連動する) */
export type ParticleRandomSource = "self" | "base" | "baseInverse";

/** カーブ (キーは [t, v]、3, 4 番目の要素は接線として予約。v1 は折れ線だけ) */
export interface IParticleCurve {
    /** 横軸 (life は寿命の割合 (0 - 1)、age は生まれてからの秒数、emitterTime はエミッタの経過秒数。既定は life) */
    over?: "life" | "age" | "emitterTime";
    keys: number[][];
}

interface IEnableable {
    enabled?: boolean;
}

/** スカラー値 (数値だけを書くと Constant) */
export type ParticleScalarValue =
    | number
    | (IEnableable & { const: number })
    | (IEnableable & { range: [number, number]; source?: ParticleRandomSource })
    | (IEnableable & { curve: IParticleCurve })
    | (IEnableable & { rangeCurve: [IParticleCurve, IParticleCurve]; source?: ParticleRandomSource });

/**
 * 回転の値 (度)
 * スカラー値だけを書くと Z 軸 (画面内) の回転になる
 * `{ x, y, z }` で軸ごとに書くと、Z, X, Y の順に回す
 */
export type ParticleRotationValue =
    | ParticleScalarValue
    | (IEnableable & { x?: ParticleScalarValue; y?: ParticleScalarValue; z?: ParticleScalarValue });

export interface IParticleGradient {
    keys: [number, ParticleColor][];
}

/** 色の値 (色だけを書くと Constant) */
export type ParticleColorValue =
    | ParticleColor
    | (IEnableable & { const: ParticleColor })
    | (IEnableable & { range: [ParticleColor, ParticleColor]; source?: ParticleRandomSource })
    | (IEnableable & { gradient: IParticleGradient })
    | (IEnableable & { randomFromGradient: IParticleGradient; source?: ParticleRandomSource });

export type ParticleDirection = "+x" | "-x" | "+y" | "-y";

export interface IParticleSpawn extends IEnableable {
    /** rate: 1 秒あたりの数, fill: 実効の上限まで常に補充する, none: バーストと Emit だけ */
    mode: "rate" | "fill" | "none";
    rate?: ParticleScalarValue;
    /** fill のときの 1 秒あたりの上限 */
    maxPerSecond?: number;
    bursts?: (IEnableable & {
        /** 最初のバーストの時刻 (秒, 既定 0) */
        time?: number;
        count: ParticleScalarValue;
        /** 間隔 (秒, Range なら毎回引き直す。既定 1) */
        interval?: ParticleScalarValue;
        /** 回数 (0 は無限, 既定 1) */
        cycles?: number;
    })[];
}

export interface IParticleShape extends IEnableable {
    type: "point" | "circle" | "box" | "cameraRect";
    radius?: number;
    /** box の大きさ [w, h, d] */
    size?: ParticleVec;
    offset?: ParticleVec;
    /** cameraRect: どの辺に沿って出すか (既定 all) */
    region?: "all" | ParticleDirection;
    /** cameraRect: region の辺から内側への帯の幅 (矩形の大きさに対する割合, 既定 1) */
    band?: number;
    /** cameraRect: 矩形を外側に広げる量 (px) */
    margin?: number;
    /** cameraRect: z の範囲 */
    zRange?: [number, number];
}

export type IParticleForce =
    | (IEnableable & { type: "constant"; accel?: ParticleVec; addParam?: string })
    | (IEnableable & { type: "random"; accel: { range: [ParticleVec, ParticleVec] } });

export interface IParticleSpriteRenderer extends IEnableable {
    type: "sprite";
    texture?: string;
    pivot?: [number, number];
    blend?: "normal" | "add" | "multiply";
    lit?: boolean;
    align?: "none" | "velocity";
    stretch?: { speedScale?: number; lengthScale?: number };
    flipbook?: IEnableable & {
        cols: number;
        rows: number;
        frameRange?: [number, number];
        mode?: "lifetime" | "fps";
        cycles?: number;
        fps?: number;
        randomStart?: boolean;
    };
    order?: number;
    filter?: "nearest" | "linear";
    pixelSnap?: boolean;
    projection?: "ortho" | { type: "perspective"; focalLength: number };
    sortByDepth?: boolean;
}

export interface IParticleEmitter extends IEnableable {
    id: string;
    capacity: number;
    simulationSpace?: "world" | "local";
    spawn?: IParticleSpawn;
    shape?: IParticleShape;
    /** 秒 (省略すると無限、kill で消す) */
    lifetime?: ParticleScalarValue;
    size?: ParticleScalarValue;
    rotation?: ParticleRotationValue;
    color?: ParticleColorValue;
    velocity?: IEnableable & { x?: ParticleScalarValue; y?: ParticleScalarValue; z?: ParticleScalarValue };
    forces?: IParticleForce[];
    velocityOverLife?: IEnableable & { x?: ParticleScalarValue; y?: ParticleScalarValue; z?: ParticleScalarValue };
    sway?: IEnableable & {
        axis?: "x" | "y" | "z";
        wave?: "sin" | "triangle";
        amplitude: ParticleScalarValue;
        period?: ParticleScalarValue;
    };
    limitSpeed?: IEnableable & { max: ParticleScalarValue; dampen?: number };
    /** 度/秒 (書き方は rotation と同じ) */
    angularVelocity?: ParticleRotationValue;
    sizeOverLife?: ParticleScalarValue;
    alphaOverLife?: ParticleScalarValue;
    colorOverLife?: ParticleColorValue;
    kill?: IEnableable & {
        outsideCamera?: IEnableable & { edges?: ParticleDirection[]; margin?: number };
    };
    renderers?: IParticleSpriteRenderer[];
    /** プラグイン用の置き場 (`"<プラグイン名>.<機能>": {...}`) */
    extensions?: Record<string, unknown>;
}

export interface IParticleParam {
    name: string;
    type: "float" | "vec2" | "vec3" | "color";
    default?: number | number[] | string;
}

/** パーティクルエフェクトの定義です。 */
export interface IParticleEffect {
    schemaVersion: number;
    name?: unknown;
    /** 乱数のシードの既定値 */
    seed?: number;
    /** prewarm() を引数なしで呼んだときの秒数 */
    prewarm?: number;
    params?: IParticleParam[];
    emitters: IParticleEmitter[];
    extensions?: Record<string, unknown>;
    [key: string]: unknown;
}

//------------------------------------------------------------------------------
// upgrade
//------------------------------------------------------------------------------

/** 現在のスキーマのバージョン */
export const PARTICLE_SCHEMA_VERSION = 1;

/**
 * 古い形式の定義を現在の形式に変換します。(何度適用しても結果は同じ)
 * 未知のプロパティは消さずに残します。(compile が警告を出して無視する)
 * 入力は変更せず、新しいオブジェクトを返します。
 */
export function upgradeParticleEffect(json: unknown): IParticleEffect {
    if (typeof json !== "object" || json === null || Array.isArray(json)) {
        throw new Error("upgradeParticleEffect: definition must be an object");
    }
    const def = structuredClone(json) as IParticleEffect;
    const version = def.schemaVersion ?? 1;
    if (version > PARTICLE_SCHEMA_VERSION) {
        throw new Error(`upgradeParticleEffect: unsupported schemaVersion (${version})`);
    }
    // v1 が最初の形式なので、今は schemaVersion を補うだけ
    def.schemaVersion = PARTICLE_SCHEMA_VERSION;
    def.emitters ??= [];
    return def;
}

//------------------------------------------------------------------------------
// compile (WASM に依存しない純粋な変換)
//------------------------------------------------------------------------------

/** compile 後の描画器の情報 (インデックスは全エミッタの renderers を順に並べたもの) */
export interface CompiledParticleRenderer {
    emitterIndex: number;
    emitterId: string;
    texture: string | undefined;
    blend: "normal" | "add" | "multiply";
    lit: boolean;
    filter: "nearest" | "linear";
    order: number;
}

export interface CompiledParticleEffect {
    /**
     * LNParticleEffectDesc_CreateFromBinary に渡すバイナリ
     * ファイル形式としての互換性は保証しない
     * 保存せず、定義の JSON から作り直すこと
     */
    binary: Uint8Array;
    warnings: string[];
    seed: number;
    prewarm: number;
    /** 公開パラメータの名前 -> スロット */
    params: Map<string, { slot: number; type: IParticleParam["type"] }>;
    /** エミッタの id -> インデックス */
    emitters: Map<string, number>;
    renderers: CompiledParticleRenderer[];
}

export const PARTICLE_CURVE_SAMPLES = 64;
export const PARTICLE_PARAM_SLOTS = 8;
const MAGIC = 0x45504e4c; // "LNPE"
const BINARY_VERSION = 1;

const SCALAR_NONE = 0, SCALAR_CONST = 1, SCALAR_RANGE = 2, SCALAR_CURVE = 3, SCALAR_RANGE_CURVE = 4;
const COLOR_NONE = 0, COLOR_CONST = 1, COLOR_RANGE = 2, COLOR_GRADIENT = 3, COLOR_RANDOM_FROM_GRADIENT = 4;
const SOURCES: Record<string, number> = { self: 0, base: 1, baseInverse: 2 };
const DOMAINS: Record<string, number> = { life: 0, age: 1, emitterTime: 2 };
const REGIONS: Record<string, number> = { all: 0, "+x": 1, "-x": 2, "+y": 3, "-y": 4 };
const EDGE_BITS: Record<string, number> = { "+x": 1, "-x": 2, "+y": 4, "-y": 8 };

// 未知のプロパティの検出に使う、オブジェクトの種類ごとの既知のキー
const KEYS = {
    effect: ["schemaVersion", "name", "seed", "prewarm", "params", "emitters", "extensions"],
    param: ["name", "type", "default"],
    emitter: [
        "id", "capacity", "simulationSpace", "spawn", "shape", "lifetime", "size", "rotation", "color", "velocity",
        "forces", "velocityOverLife", "sway", "limitSpeed", "angularVelocity", "sizeOverLife", "alphaOverLife",
        "colorOverLife", "kill", "renderers", "extensions", "enabled",
    ],
    spawn: ["mode", "rate", "maxPerSecond", "bursts", "enabled"],
    burst: ["time", "count", "interval", "cycles", "enabled"],
    shape: ["type", "radius", "size", "offset", "region", "band", "margin", "zRange", "enabled"],
    xyz: ["x", "y", "z", "enabled"],
    force: ["type", "accel", "addParam", "enabled"],
    sway: ["axis", "wave", "amplitude", "period", "enabled"],
    limitSpeed: ["max", "dampen", "enabled"],
    kill: ["outsideCamera", "enabled"],
    outsideCamera: ["edges", "margin", "enabled"],
    renderer: [
        "type", "texture", "pivot", "blend", "lit", "align", "stretch", "flipbook", "order", "filter", "pixelSnap",
        "projection", "sortByDepth", "enabled",
    ],
    stretch: ["speedScale", "lengthScale"],
    flipbook: ["cols", "rows", "frameRange", "mode", "cycles", "fps", "randomStart", "enabled"],
    value: ["const", "range", "curve", "rangeCurve", "gradient", "randomFromGradient", "source", "enabled"],
    curve: ["over", "keys"],
} as const;

class BinaryWriter {
    private _buf = new ArrayBuffer(4096);
    private _view = new DataView(this._buf);
    private _pos = 0;

    private _reserve(n: number): void {
        if (this._pos + n <= this._buf.byteLength) return;
        let size = this._buf.byteLength * 2;
        while (size < this._pos + n) {
            size *= 2;
        }
        const next = new ArrayBuffer(size);
        new Uint8Array(next).set(new Uint8Array(this._buf, 0, this._pos));
        this._buf = next;
        this._view = new DataView(next);
    }

    u32(v: number): void {
        this._reserve(4);
        this._view.setUint32(this._pos, v >>> 0, true);
        this._pos += 4;
    }

    i32(v: number): void {
        this._reserve(4);
        this._view.setInt32(this._pos, v, true);
        this._pos += 4;
    }

    f32(v: number): void {
        this._reserve(4);
        this._view.setFloat32(this._pos, v, true);
        this._pos += 4;
    }

    bytes(): Uint8Array {
        return new Uint8Array(this._buf.slice(0, this._pos));
    }
}

type Rgba = [number, number, number, number];

// eslint-disable-next-line @typescript-eslint/no-explicit-any
function isObject(v: unknown): v is Record<string, any> {
    return typeof v === "object" && v !== null && !Array.isArray(v);
}

/** 省略されておらず、`enabled: false` でもないかどうかを返します。 */
function isEnabled(v: unknown): boolean {
    if (v === undefined || v === null) return false;
    return !(isObject(v) && v.enabled === false);
}

class Compiler {
    readonly warnings: string[] = [];
    private readonly _curves: { domain: number; t0: number; t1: number; values: Float32Array }[] = [];
    private readonly _gradients: Float32Array[] = [];
    private readonly _params = new Map<string, { slot: number; type: IParticleParam["type"] }>();

    constructor(private readonly _def: IParticleEffect) {}

    warn(path: string, message: string): void {
        this.warnings.push(`${path}: ${message}`);
    }

    checkKeys(obj: unknown, known: readonly string[], path: string): void {
        if (!isObject(obj)) return;
        for (const key of Object.keys(obj)) {
            if (!known.includes(key)) {
                this.warn(path, `ignoring unknown property "${key}"`);
            }
        }
    }

    compile(): CompiledParticleEffect {
        const def = this._def;
        if (def.schemaVersion !== PARTICLE_SCHEMA_VERSION) {
            throw new Error(`compileParticleEffect: unsupported schemaVersion ${def.schemaVersion}. Pass the definition through upgradeParticleEffect first`);
        }
        this.checkKeys(def, KEYS.effect, "effect");

        // 公開パラメータ
        const paramDefaults: Rgba[] = [];
        (def.params ?? []).forEach((p, i) => {
            const path = `params[${i}]`;
            this.checkKeys(p, KEYS.param, path);
            if (paramDefaults.length >= PARTICLE_PARAM_SLOTS) {
                this.warn(path, `at most ${PARTICLE_PARAM_SLOTS} public parameters are allowed. Ignoring`);
                return;
            }
            if (this._params.has(p.name)) {
                this.warn(path, `duplicate parameter name "${p.name}". Ignoring`);
                return;
            }
            this._params.set(p.name, { slot: paramDefaults.length, type: p.type });
            paramDefaults.push(paramToVec4(p.type, p.default, path, this));
        });

        // エミッタは先に変換してカーブとグラデーションを集め、ヘッダの後ろに書く
        const emitterIds = new Map<string, number>();
        const renderers: CompiledParticleRenderer[] = [];
        const body = new BinaryWriter();
        const emitters = def.emitters.filter((e, i) => {
            if (e.enabled === false) return false;
            if (!isObject(e)) {
                this.warn(`emitters[${i}]`, "emitter must be an object. Ignoring");
                return false;
            }
            return true;
        });
        emitters.forEach((e, index) => {
            const path = `emitters[${e.id ?? index}]`;
            if (emitterIds.has(e.id)) {
                this.warn(path, `duplicate emitter id "${e.id}"`);
            }
            emitterIds.set(e.id, index);
            this.writeEmitter(body, e, index, path, renderers);
        });

        const w = new BinaryWriter();
        w.u32(MAGIC);
        w.u32(BINARY_VERSION);
        w.u32(paramDefaults.length);
        for (const v of paramDefaults) {
            v.forEach((x) => w.f32(x));
        }
        w.u32(this._curves.length);
        for (const c of this._curves) {
            w.u32(c.domain);
            w.f32(c.t0);
            w.f32(c.t1);
            c.values.forEach((x) => w.f32(x));
        }
        w.u32(this._gradients.length);
        for (const g of this._gradients) {
            g.forEach((x) => w.f32(x));
        }
        w.u32(emitters.length);
        const head = w.bytes();
        const tail = body.bytes();
        const binary = new Uint8Array(head.length + tail.length);
        binary.set(head, 0);
        binary.set(tail, head.length);

        return {
            binary,
            warnings: this.warnings,
            seed: def.seed ?? 0,
            prewarm: def.prewarm ?? 0,
            params: this._params,
            emitters: emitterIds,
            renderers,
        };
    }

    //--------------------------------------------------------------------------
    // エミッタ
    //--------------------------------------------------------------------------

    private writeEmitter(
        w: BinaryWriter, e: IParticleEmitter, index: number, path: string, renderers: CompiledParticleRenderer[]): void {
        this.checkKeys(e, KEYS.emitter, path);
        const capacity = Math.max(0, Math.floor(e.capacity ?? 0));
        if (capacity === 0) {
            this.warn(path, "capacity is 0, so no particles will be emitted");
        }
        w.u32(capacity);
        w.u32(e.simulationSpace === "local" ? 1 : 0);

        // spawn
        const spawn = isEnabled(e.spawn) ? e.spawn! : undefined;
        this.checkKeys(spawn, KEYS.spawn, `${path}.spawn`);
        w.u32(spawn?.mode === "rate" ? 1 : spawn?.mode === "fill" ? 2 : 0);
        this.writeScalar(w, spawn?.mode === "rate" ? spawn.rate : undefined, `${path}.spawn.rate`);
        w.f32(spawn?.maxPerSecond ?? 0);
        const bursts = (spawn?.bursts ?? []).filter(isEnabled);
        w.u32(bursts.length);
        bursts.forEach((b, i) => {
            const bp = `${path}.spawn.bursts[${i}]`;
            this.checkKeys(b, KEYS.burst, bp);
            w.f32(b.time ?? 0);
            this.writeScalar(w, b.count, `${bp}.count`);
            this.writeScalar(w, b.interval ?? 1, `${bp}.interval`);
            w.u32(Math.max(0, Math.floor(b.cycles ?? 1)));
        });

        // shape
        const shape = isEnabled(e.shape) ? e.shape! : undefined;
        const sp = `${path}.shape`;
        this.checkKeys(shape, KEYS.shape, sp);
        const shapeTypes: Record<string, number> = { point: 0, circle: 1, box: 2, cameraRect: 3 };
        w.u32(this.lookup(shapeTypes, shape?.type ?? "point", `${sp}.type`));
        this.writeVec(w, shape?.offset);
        w.f32(shape?.radius ?? 0);
        this.writeVec(w, shape?.size);
        w.u32(this.lookup(REGIONS, shape?.region ?? "all", `${sp}.region`));
        w.f32(shape?.band ?? 1);
        w.f32(shape?.margin ?? 0);
        const z = this.orderedPair(shape?.zRange ?? [0, 0], `${sp}.zRange`);
        w.f32(z[0]);
        w.f32(z[1]);

        // 開始値
        this.writeScalar(w, e.lifetime, `${path}.lifetime`);
        this.writeScalar(w, e.size ?? 1, `${path}.size`);
        this.writeRotation(w, e.rotation, `${path}.rotation`);
        this.writeColor(w, e.color, `${path}.color`);
        const vel = isEnabled(e.velocity) ? e.velocity! : undefined;
        this.checkKeys(vel, KEYS.xyz, `${path}.velocity`);
        this.writeScalar(w, vel?.x, `${path}.velocity.x`);
        this.writeScalar(w, vel?.y, `${path}.velocity.y`);
        this.writeScalar(w, vel?.z, `${path}.velocity.z`);
        this.writeRotation(w, e.angularVelocity, `${path}.angularVelocity`);

        // forces
        const forces = (e.forces ?? []).filter(isEnabled);
        w.u32(forces.length);
        forces.forEach((f, i) => {
            const fp = `${path}.forces[${i}]`;
            this.checkKeys(f, KEYS.force, fp);
            if (f.type === "random") {
                const range = isObject(f.accel) && Array.isArray(f.accel.range) ? f.accel.range : [[0, 0], [0, 0]];
                w.u32(1);
                this.writeVec(w, range[0] as ParticleVec);
                this.writeVec(w, range[1] as ParticleVec);
                w.i32(-1);
            } else {
                const type = (f as { type: unknown }).type;
                if (type !== "constant") {
                    this.warn(fp, `treating unknown type "${String(type)}" as constant`);
                }
                const cf = f as { accel?: ParticleVec; addParam?: string };
                w.u32(0);
                this.writeVec(w, cf.accel);
                this.writeVec(w, undefined);
                let slot = -1;
                if (cf.addParam !== undefined) {
                    const p = this._params.get(cf.addParam);
                    if (p) {
                        slot = p.slot;
                    } else {
                        this.warn(fp, `parameter "${cf.addParam}" is not in params`);
                    }
                }
                w.i32(slot);
            }
        });

        // velocityOverLife
        const vol = isEnabled(e.velocityOverLife) ? e.velocityOverLife! : undefined;
        this.checkKeys(vol, KEYS.xyz, `${path}.velocityOverLife`);
        this.writeScalar(w, vol?.x, `${path}.velocityOverLife.x`);
        this.writeScalar(w, vol?.y, `${path}.velocityOverLife.y`);
        this.writeScalar(w, vol?.z, `${path}.velocityOverLife.z`);

        // sway
        const sway = isEnabled(e.sway) ? e.sway! : undefined;
        this.checkKeys(sway, KEYS.sway, `${path}.sway`);
        w.u32(sway ? 1 : 0);
        w.u32(this.lookup({ x: 0, y: 1, z: 2 }, sway?.axis ?? "x", `${path}.sway.axis`));
        w.u32(this.lookup({ sin: 0, triangle: 1 }, sway?.wave ?? "sin", `${path}.sway.wave`));
        this.writeScalar(w, sway?.amplitude, `${path}.sway.amplitude`);
        this.writeScalar(w, sway?.period ?? 1, `${path}.sway.period`);

        // limitSpeed
        const limit = isEnabled(e.limitSpeed) ? e.limitSpeed! : undefined;
        this.checkKeys(limit, KEYS.limitSpeed, `${path}.limitSpeed`);
        w.u32(limit ? 1 : 0);
        this.writeScalar(w, limit?.max, `${path}.limitSpeed.max`);
        w.f32(limit?.dampen ?? 1);

        // OverLife
        this.writeScalar(w, e.sizeOverLife, `${path}.sizeOverLife`);
        this.writeScalar(w, e.alphaOverLife, `${path}.alphaOverLife`);
        this.writeColor(w, e.colorOverLife, `${path}.colorOverLife`);

        // kill
        const kill = isEnabled(e.kill) ? e.kill! : undefined;
        this.checkKeys(kill, KEYS.kill, `${path}.kill`);
        const outside = kill && isEnabled(kill.outsideCamera) ? kill.outsideCamera! : undefined;
        this.checkKeys(outside, KEYS.outsideCamera, `${path}.kill.outsideCamera`);
        let edges = 0;
        for (const edge of outside?.edges ?? ["+x", "-x", "+y", "-y"]) {
            edges |= this.lookup(EDGE_BITS, edge, `${path}.kill.outsideCamera.edges`);
        }
        w.u32(outside ? 1 : 0);
        w.u32(edges);
        w.f32(outside?.margin ?? 0);

        // renderers
        const rs = (e.renderers ?? []).filter(isEnabled);
        w.u32(rs.length);
        rs.forEach((r, i) => {
            const rp = `${path}.renderers[${i}]`;
            this.checkKeys(r, KEYS.renderer, rp);
            if (r.type !== "sprite") {
                this.warn(rp, `treating unknown type "${String(r.type)}" as sprite`);
            }
            this.checkKeys(r.stretch, KEYS.stretch, `${rp}.stretch`);
            const fb = isEnabled(r.flipbook) ? r.flipbook! : undefined;
            this.checkKeys(fb, KEYS.flipbook, `${rp}.flipbook`);
            const perspective = typeof r.projection === "object" && r.projection?.type === "perspective";
            const blend = r.blend ?? "normal";
            if (!["normal", "add", "multiply"].includes(blend)) {
                this.warn(rp, `unknown blend "${blend}"`);
            }

            const pivot = r.pivot ?? [0.5, 0.5];
            w.f32(pivot[0]);
            w.f32(pivot[1]);
            w.u32(this.lookup({ none: 0, velocity: 1 }, r.align ?? "none", `${rp}.align`));
            w.f32(r.stretch?.speedScale ?? 0);
            w.f32(r.stretch?.lengthScale ?? 1);

            const cols = Math.max(1, Math.floor(fb?.cols ?? 1));
            const rows = Math.max(1, Math.floor(fb?.rows ?? 1));
            const last = cols * rows - 1;
            let range = fb?.frameRange ?? [0, last];
            range = this.orderedPair(range, `${rp}.flipbook.frameRange`);
            const start = Math.min(Math.max(0, Math.floor(range[0])), last);
            const end = Math.min(Math.max(start, Math.floor(range[1])), last);
            w.u32(fb ? 1 : 0);
            w.u32(cols);
            w.u32(rows);
            w.u32(start);
            w.u32(end);
            w.u32(this.lookup({ lifetime: 0, fps: 1 }, fb?.mode ?? "lifetime", `${rp}.flipbook.mode`));
            w.f32(fb?.cycles ?? 1);
            w.f32(fb?.fps ?? 10);
            w.u32(fb?.randomStart ? 1 : 0);

            w.u32(r.pixelSnap ? 1 : 0);
            w.u32(perspective ? 1 : 0);
            let focal = perspective ? (r.projection as { focalLength: number }).focalLength : 1000;
            if (!(focal > 0)) {
                this.warn(rp, "focalLength must be positive. Using 1000");
                focal = 1000;
            }
            w.f32(focal);
            // 加算の粒は順序で結果が変わらないので、既定では並べ替えない
            w.u32((r.sortByDepth ?? (perspective && blend !== "add")) ? 1 : 0);

            renderers.push({
                emitterIndex: index,
                emitterId: e.id,
                texture: r.texture,
                blend: blend as CompiledParticleRenderer["blend"],
                lit: r.lit ?? false,
                filter: r.filter ?? "nearest",
                order: r.order ?? 0,
            });
        });
    }

    //--------------------------------------------------------------------------
    // 値
    //--------------------------------------------------------------------------

    private lookup(table: Record<string, number>, key: string, path: string): number {
        const v = table[key];
        if (v === undefined) {
            this.warn(path, `unknown value "${key}". Using the default`);
            return 0;
        }
        return v;
    }

    private orderedPair(pair: [number, number], path: string): [number, number] {
        if (pair[0] > pair[1]) {
            this.warn(path, `range is reversed ([${pair[0]}, ${pair[1]}]). Swapping`);
            return [pair[1], pair[0]];
        }
        return [pair[0], pair[1]];
    }

    private writeVec(w: BinaryWriter, v: ParticleVec | number[] | undefined): void {
        w.f32(v?.[0] ?? 0);
        w.f32(v?.[1] ?? 0);
        w.f32(v?.[2] ?? 0);
    }

    private source(v: { source?: string }, path: string): number {
        return this.lookup(SOURCES, v.source ?? "self", `${path}.source`);
    }

    private addCurve(c: IParticleCurve, path: string): number {
        this.checkKeys(c, KEYS.curve, path);
        const keys = (c.keys ?? [])
            .filter((k) => Array.isArray(k) && k.length >= 2)
            .map((k) => [k[0], k[1]] as [number, number])
            .sort((a, b) => a[0] - b[0]);
        if (keys.length === 0) {
            this.warn(path, "keys is missing. Using 0");
            keys.push([0, 0]);
        }
        const t0 = keys[0][0];
        const t1 = keys[keys.length - 1][0];
        const values = new Float32Array(PARTICLE_CURVE_SAMPLES);
        for (let i = 0; i < PARTICLE_CURVE_SAMPLES; i++) {
            const t = t1 > t0 ? t0 + (t1 - t0) * (i / (PARTICLE_CURVE_SAMPLES - 1)) : t0;
            values[i] = samplePolyline(keys, t);
        }
        this._curves.push({ domain: this.lookup(DOMAINS, c.over ?? "life", `${path}.over`), t0, t1, values });
        return this._curves.length - 1;
    }

    private addGradient(g: IParticleGradient, path: string): number {
        const keys = (g?.keys ?? [])
            .map((k) => [k[0], parseColor(k[1], `${path}.keys`, this)] as [number, Rgba])
            .sort((a, b) => a[0] - b[0]);
        if (keys.length === 0) {
            this.warn(path, "keys is missing. Using white");
            keys.push([0, [1, 1, 1, 1]]);
        }
        const lut = new Float32Array(PARTICLE_CURVE_SAMPLES * 4);
        for (let i = 0; i < PARTICLE_CURVE_SAMPLES; i++) {
            const t = i / (PARTICLE_CURVE_SAMPLES - 1);
            for (let c = 0; c < 4; c++) {
                lut[i * 4 + c] = samplePolyline(keys.map((k) => [k[0], k[1][c]] as [number, number]), t);
            }
        }
        this._gradients.push(lut);
        return this._gradients.length - 1;
    }

    /** Scalar = u32 kind, u32 source, f32 a, f32 b, i32 curveA, i32 curveB */
    private writeScalar(w: BinaryWriter, value: ParticleScalarValue | undefined, path: string): void {
        let kind = SCALAR_NONE, source = 0, a = 0, b = 0, ca = -1, cb = -1;
        const v = value;
        if (typeof v === "number") {
            kind = SCALAR_CONST;
            a = b = v;
        } else if (isObject(v) && v.enabled !== false) {
            this.checkKeys(v, KEYS.value, path);
            if ("const" in v) {
                kind = SCALAR_CONST;
                a = b = Number(v.const);
            } else if ("range" in v) {
                kind = SCALAR_RANGE;
                [a, b] = this.orderedPair(v.range, `${path}.range`);
                source = this.source(v, path);
            } else if ("curve" in v) {
                kind = SCALAR_CURVE;
                ca = this.addCurve(v.curve, `${path}.curve`);
            } else if ("rangeCurve" in v) {
                kind = SCALAR_RANGE_CURVE;
                ca = this.addCurve(v.rangeCurve[0], `${path}.rangeCurve[0]`);
                cb = this.addCurve(v.rangeCurve[1], `${path}.rangeCurve[1]`);
                source = this.source(v, path);
            } else {
                this.warn(path, "value kind (const / range / curve / rangeCurve) is missing. Ignoring");
            }
        } else if (v !== undefined && !isObject(v)) {
            this.warn(path, "invalid value format. Ignoring");
        }
        w.u32(kind);
        w.u32(source);
        w.f32(a);
        w.f32(b);
        w.i32(ca);
        w.i32(cb);
    }

    /** Scalar[3] (X, Y, Z) を書きます。(スカラー値だけなら Z 軸) */
    private writeRotation(w: BinaryWriter, value: ParticleRotationValue | undefined, path: string): void {
        if (isObject(value) && ("x" in value || "y" in value || "z" in value)) {
            const v = isEnabled(value) ? value : undefined;
            this.checkKeys(v, KEYS.xyz, path);
            this.writeScalar(w, v?.x, `${path}.x`);
            this.writeScalar(w, v?.y, `${path}.y`);
            this.writeScalar(w, v?.z, `${path}.z`);
        } else {
            this.writeScalar(w, undefined, `${path}.x`);
            this.writeScalar(w, undefined, `${path}.y`);
            this.writeScalar(w, value as ParticleScalarValue | undefined, path);
        }
    }

    /** Color = u32 kind, u32 source, f32[4] a, f32[4] b, i32 gradient */
    private writeColor(w: BinaryWriter, value: ParticleColorValue | undefined, path: string): void {
        let kind = COLOR_NONE, source = 0, g = -1;
        const v = value;
        let a: Rgba = [1, 1, 1, 1];
        let b: Rgba = [1, 1, 1, 1];
        if (typeof v === "string" || Array.isArray(v)) {
            kind = COLOR_CONST;
            a = b = parseColor(v, path, this);
        } else if (isObject(v) && v.enabled !== false) {
            this.checkKeys(v, KEYS.value, path);
            if ("const" in v) {
                kind = COLOR_CONST;
                a = b = parseColor(v.const, path, this);
            } else if ("range" in v) {
                kind = COLOR_RANGE;
                a = parseColor(v.range[0], path, this);
                b = parseColor(v.range[1], path, this);
                source = this.source(v, path);
            } else if ("gradient" in v) {
                kind = COLOR_GRADIENT;
                g = this.addGradient(v.gradient, `${path}.gradient`);
            } else if ("randomFromGradient" in v) {
                kind = COLOR_RANDOM_FROM_GRADIENT;
                g = this.addGradient(v.randomFromGradient, `${path}.randomFromGradient`);
                source = this.source(v, path);
            } else {
                this.warn(path, "value kind (const / range / gradient / randomFromGradient) is missing. Ignoring");
            }
        }
        w.u32(kind);
        w.u32(source);
        a.forEach((x) => w.f32(x));
        b.forEach((x) => w.f32(x));
        w.i32(g);
    }
}

function samplePolyline(keys: [number, number][], t: number): number {
    if (t <= keys[0][0]) return keys[0][1];
    for (let k = 0; k + 1 < keys.length; k++) {
        const [ta, va] = keys[k];
        const [tb, vb] = keys[k + 1];
        if (t <= tb) {
            return tb > ta ? va + (vb - va) * ((t - ta) / (tb - ta)) : vb;
        }
    }
    return keys[keys.length - 1][1];
}

/** `"#rrggbb"` / `"#rrggbbaa"` / [r, g, b, a?] を 0 - 1 の RGBA に変換します。 */
export function parseParticleColor(c: ParticleColor): Rgba | undefined {
    if (Array.isArray(c)) {
        if (c.length < 3) return undefined;
        return [c[0], c[1], c[2], c[3] ?? 1];
    }
    const m = /^#([0-9a-fA-F]{6})([0-9a-fA-F]{2})?$/.exec(c);
    if (!m) {
        return undefined;
    }
    const n = parseInt(m[1], 16);
    const a = m[2] ? parseInt(m[2], 16) : 255;
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255, a / 255];
}

function parseColor(c: unknown, path: string, compiler: Compiler): Rgba {
    const rgba = parseParticleColor(c as ParticleColor);
    if (!rgba) {
        compiler.warn(path, `cannot parse color ${JSON.stringify(c)}. Using white`);
        return [1, 1, 1, 1];
    }
    return rgba;
}

function paramToVec4(type: IParticleParam["type"], value: IParticleParam["default"], path: string, compiler: Compiler): Rgba {
    if (value === undefined) return type === "color" ? [1, 1, 1, 1] : [0, 0, 0, 0];
    if (type === "color") return parseColor(value, `${path}.default`, compiler);
    const v = typeof value === "number" ? [value] : Array.isArray(value) ? value : [];
    return [v[0] ?? 0, v[1] ?? 0, v[2] ?? 0, v[3] ?? 0];
}

/**
 * 定義の検証、既定値の補完、カーブの LUT 化をして、C++ に渡すバイナリにします。(WASM には依存しない)
 * 範囲の上下が逆の値は並べ直し、未知のプロパティは無視して、それぞれ warnings に記録します。
 */
export function compileParticleEffect(def: IParticleEffect): CompiledParticleEffect {
    return new Compiler(def).compile();
}

//------------------------------------------------------------------------------
// ParticleEffectDesc
//------------------------------------------------------------------------------

/**
 * パーティクルエフェクトの定義です。(C++ 側の LNParticleEffectDesc)
 *
 * GPU リソースを持たないので、Residency やデバイスロストの影響を受けません。
 * テクスチャ、ブレンド、照明は描画時に渡す Material で決まります。
 * `renderers` の情報 (texture / blend / lit / filter) をもとに、描画器ごとに Material を用意してください。
 */
export class ParticleEffectDesc extends LuminoObject {
    private constructor(readonly compiled: CompiledParticleEffect) {
        super();
    }

    /**
     * 定義を変換して C++ に 1 回だけ送ります。(警告は Logger に出す)
     * 古い形式の定義は先に `upgradeParticleEffect` を通してください。
     */
    static compile(def: IParticleEffect): ParticleEffectDesc {
        const compiled = compileParticleEffect(def);
        for (const w of compiled.warnings) {
            Logger.warning(`ParticleEffect: ${w}`);
        }
        const m = Runtime.module;
        const ptr = m._malloc(compiled.binary.length);
        try {
            m.HEAPU8.set(compiled.binary, ptr);
            const handle = Runtime.safeCallWithReturnHandle((out) =>
                (API.LNParticleEffectDesc_CreateFromBinary as (d: number, s: number, o: number) => number)(
                    ptr, compiled.binary.length, out));
            const desc = new ParticleEffectDesc(compiled);
            desc._setHandle(handle, true);
            return desc;
        } finally {
            m._free(ptr);
        }
    }

    /** 描画器の一覧 (全エミッタの renderers を順に並べたもの、インデックスが rendererIndex) */
    get renderers(): readonly CompiledParticleRenderer[] {
        return this.compiled.renderers;
    }

    /**
     * 描画器が使うテクスチャを設定します。
     * C++ には大きさ (px) だけを渡し、粒の大きさ 1 がコマ 1 つ分になります。
     * テクスチャ自体は描画時の Material に設定してください。
     */
    setTexture(rendererIndex: number, texture: Texture): void {
        this.setTextureSize(rendererIndex, texture.width, texture.height);
    }

    /** 描画器が使うテクスチャの大きさ (px) を設定します。 */
    setTextureSize(rendererIndex: number, width: number, height: number): void {
        Runtime.safeCall(() =>
            (API.LNParticleEffectDesc_SetTextureSize as (d: number, i: number, w: number, h: number) => number)(
                this._handle, rendererIndex, width, height));
    }
}
