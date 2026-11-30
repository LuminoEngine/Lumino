import { LuminoObject } from "./LuminoObject";
import type { GraphicsContext } from "./GraphicsContext";
import type { ResidentResource } from "./ResidencyManager";
import { API, Runtime } from "./Runtime";

/**
 * コンパイル済みシェーダ (.lcsh) から構築した GPU シェーダモジュールとパイプラインレイアウトを保持する共有オブジェクトです。
 *
 * `Material.createFromShader` で作った Material はこれらを共有します。
 * 同一 Shader から Material を何個作っても GPU リソースは増えません。
 *
 * ```ts
 * const shader = Shader.createFromCompiledShader(bloomShaderData);
 * const passA = Material.createFromShader(shader);
 * const passB = Material.createFromShader(shader);  // モジュールは共有される
 * ```
 *
 * 共有できているかは `GraphicsContext.getProfiler().shaderPassCount` で確認できます。
 *
 * GPU 側のリソースは最初に使う Material の描画時に作成されます。
 * バイナリは JS 側に保持しているため、Residency 管理による解放やデバイスロストの後も再生成されます。
 */
export class Shader extends LuminoObject implements ResidentResource {
    private _data: Uint8Array;
    private _lastUsedFrame = 0;

    get lastUsedFrame(): number { return this._lastUsedFrame; }

    private constructor(data: Uint8Array) {
        super();
        this._data = data;
    }

    /**
     * コンパイル済みシェーダバイナリ (.lcsh) からシェーダを作成します。(GPU 側リソースは最初の描画時に作成)
     * @param data コンパイル済みシェーダのバイナリデータ
     */
    static createFromCompiledShader(data: Uint8Array): Shader {
        return new Shader(data);
    }

    /** URL からコンパイル済みシェーダ (.lcsh) を取得してシェーダを作成します。 */
    static async loadFromURL(url: string): Promise<Shader> {
        const resp = await fetch(url);
        if (!resp.ok) throw new Error(`Failed to fetch shader: ${resp.status} ${url}`);
        return Shader.createFromCompiledShader(new Uint8Array(await resp.arrayBuffer()));
    }

    /**
     * @internal Material.ensure から呼び出されます。
     * 初回使用時に C++ Shader を作成します。
     */
    ensure(ctx: GraphicsContext): void {
        if (this._handle === 0) {
            const m = Runtime.module;
            const ptr = m._malloc(this._data.byteLength);
            try {
                m.HEAPU8.set(this._data, ptr);
                const handle = Runtime.safeCallWithReturnHandle((out) =>
                    (API.LNShader_CreateFromCompiledShader as (
                        ctx: number, data: number, size: number, out: number,
                    ) => number)(ctx.handle, ptr, this._data.byteLength, out));
                this._setHandle(handle, true);
            } finally {
                m._free(ptr);
            }
        }

        this._lastUsedFrame = ctx.currentFrame;
        ctx.residencyManager.register(this);
    }

    /**
     * @internal GPU シェーダを解放します。(次の ensure() で再生成される)
     *
     * この Shader から作られた Material は ShaderPass を参照し続けるため、解放後も描画は継続できます。
     */
    evict(): void {
        if (this._handle === 0) return;
        (API.LNObject_Release as (h: number) => number)(this._handle);
        this._handle = 0;
    }

    override dispose(): void {
        this.evict();
    }
}
