import { LuminoObject } from "./LuminoObject";
import type { Camera } from "./Camera";
import type { GraphicsContext } from "./GraphicsContext";
import type { Material } from "./Material";
import type { Mesh } from "./Mesh";
import type { ParticleInstance } from "./ParticleWorld";
import type { Matrix4x4 } from "./Matrix4x4";
import { API, Runtime } from "./Runtime";
import {
    type RenderPassDesc,
    type Transform,
    SIZEOF_RENDER_PASS_DESC,
    SIZEOF_TRANSFORM,
    SIZEOF_MATRIX,
} from "./types";
import { writeRenderPassDesc, writeTransform } from "./serialize";

export class Renderer extends LuminoObject {
    // LNRenderPassDesc 用の事前確保 WASM バッファ (初回使用時に作成し、dispose で解放する)
    private _descPtr = 0;
    private _descView: DataView | null = null;
    private _descHeapBuf: ArrayBufferLike | null = null;

    // LNTransform 用の事前確保 WASM バッファ (40 バイト)
    private _transformPtr = 0;
    private _transformView: DataView | null = null;
    private _transformHeapBuf: ArrayBufferLike | null = null;

    // LNMatrix 用の事前確保 WASM バッファ (64 バイト)
    private _matrixPtr = 0;

    // shaderPassName 用の一時文字列ポインタ (BeginRenderPass 後に解放する)
    private _lastShaderPassNamePtr = 0;

    // beginRenderPass/endRenderPass 間にバインドされるコンテキスト
    // draw 系メソッドがリソース引数の `ensure()` を呼ぶために使う
    private _boundCtx: GraphicsContext | null = null;

    /**
     * レンダーパスを開始します。
     *
     * `renderTarget` / `depthBuffer` が未設定の場合、バックバッファが使用されます。
     * カメラを指定した場合、カメラデータを View UBO にアップロードします。
     * カメラを省略すると単位行列のビューが使われます。(`drawScreenRect` だけのパス用)
     *
     * @param ctx    この Renderer を所有する GraphicsContext
     * @param desc   レンダーパスディスクリプタ
     * @param camera カメラ (省略可)
     */
    beginRenderPass(ctx: GraphicsContext, desc: RenderPassDesc, camera?: Camera): void {
        this._boundCtx = ctx;
        const ptr = this._serializeDesc(desc);
        try {
            Runtime.safeCall(() =>
                (API.LNRenderer_BeginRenderPass as (
                    r: number, ctx: number, d: number, cam: number,
                ) => number)(this._handle, ctx.handle, ptr, camera?.handle ?? 0));
        } finally {
            if (this._lastShaderPassNamePtr) {
                Runtime.module._free(this._lastShaderPassNamePtr);
                this._lastShaderPassNamePtr = 0;
            }
        }
    }

    /** 現在のレンダーパスを終了します。 */
    endRenderPass(): void {
        Runtime.safeCall(() =>
            (API.LNRenderer_EndRenderPass as (r: number) => number)(this._handle));
        this._boundCtx = null;
    }

    /**
     * メッシュの描画コマンドを内部バッファに蓄積します。
     * 蓄積されたコマンドは `endRenderPass()` 時にソート、バッチ化され、描画されます。
     * メッシュに設定されたマテリアルが使用されます。
     *
     * @param mesh      描画する Mesh
     * @param transform TRS トランスフォーム
     * @param zIndex    ソート優先度 (デフォルト 0)
     */
    drawMesh(mesh: Mesh, transform: Transform, zIndex = 0): void {
        if (!this._boundCtx) throw new Error("Renderer.drawMesh called outside of a render pass");
        mesh.ensure(this._boundCtx);
        if (mesh.handle === 0) {
            return;
        }
        const ptr = this._serializeTransform(transform);
        Runtime.safeCall(() =>
            (API.LNRenderer_DrawMesh as (
                r: number, mesh: number, t: number, z: number,
            ) => number)(this._handle, mesh.handle, ptr, zIndex));
    }

    /**
     * ステンシルマスクをプッシュします。
     *
     * mesh をステンシルバッファにのみ描画します。(カラー書き込みなし)
     * 以降の描画はマスク領域内のみに制限されます。
     * ネストできます。popStencilMask と対で呼んでください。
     * レンダーパスの depthStencil にステンシル付きバッファが必要です。
     *
     * @param mesh      マスク形状のメッシュ (アルファマスクテクスチャ付き)
     * @param transform マスクメッシュの TRS
     * @param material  マスク描画用マテリアル (StencilMask シェーダ推奨)
     */
    pushStencilMask(mesh: Mesh, transform: Transform, material: Material): void {
        if (!this._boundCtx) throw new Error("Renderer.pushStencilMask called outside of a render pass");
        mesh.ensure(this._boundCtx);
        material.ensure(this._boundCtx);
        if (mesh.handle === 0 || material.handle === 0) {
            return;
        }
        const ptr = this._serializeTransform(transform);
        Runtime.safeCall(() =>
            (API.LNRenderer_PushStencilMask as (
                r: number, mesh: number, t: number, mat: number,
            ) => number)(this._handle, mesh.handle, ptr, material.handle));
    }

    /**
     * 直前の `pushStencilMask()` と対になるマスクを解除します。
     * 内部でマスクメッシュを再描画してステンシル値をデクリメントします。
     */
    popStencilMask(): void {
        if (!this._boundCtx) throw new Error("Renderer.popStencilMask called outside of a render pass");
        Runtime.safeCall(() =>
            (API.LNRenderer_PopStencilMask as (r: number) => number)(this._handle));
    }

    /**
     * 以降の描画をシザー矩形の内側に制限します。
     *
     * 座標は現在のレンダーパスのカラーターゲットのピクセル座標 (左上原点) です。
     * ターゲットの範囲外は切り詰めるため、負の座標やターゲットより大きい矩形もそのまま渡せます。
     * 幅か高さが 0 以下なら、以降の描画は何も出力されなくなります。
     * 設定はレンダーパスの中だけで有効で、`beginRenderPass()` でターゲット全体に戻ります。
     * 呼び出しより前に積んだ描画には効きません。そのため zIndex によるソートはこの呼び出しの前後で区切られます。
     * ステンシルマスクの解除もシザーの内側だけに効きます。`pushStencilMask()` と `popStencilMask()` の間ではシザーを変えないでください。
     *
     * @param x      矩形の左端 (ピクセル、整数)
     * @param y      矩形の上端 (ピクセル、整数)
     * @param width  矩形の幅 (ピクセル、整数)
     * @param height 矩形の高さ (ピクセル、整数)
     */
    setScissorRect(x: number, y: number, width: number, height: number): void {
        if (!this._boundCtx) throw new Error("Renderer.setScissorRect called outside of a render pass");
        Runtime.safeCall(() =>
            (API.LNRenderer_SetScissorRect as (
                r: number, x: number, y: number, w: number, h: number,
            ) => number)(this._handle, x, y, width, height));
    }

    /**
     * シザー矩形をカラーターゲット全体に戻します。
     * ターゲットを覆う矩形を `setScissorRect()` に渡すのと同じです。
     */
    resetScissorRect(): void {
        // Infinity は WASM の i32 への変換で 0 になるため、int32 の最大値を使う
        this.setScissorRect(0, 0, 0x7fffffff, 0x7fffffff);
    }

    /**
     * スプライトの描画コマンドを内部バッファに蓄積します。
     *
     * size と pivot で決まるローカル矩形を `offset` だけずらし、`transform` でワールド空間へ配置します。
     * (world = transform * (localCorner + offset))
     * 位置、回転、スケールは `transform` に畳み込んでください。
     * `offset` は、Tilemap のように `transform` を共有しつつタイルごとの位置だけを変えるために使います。
     *
     * 頂点の法線は、ローカルの法線 (0, 0, 1) を `transform` の逆転置で変換して正規化したワールド座標の法線です。
     * 頂点はワールド座標でまとめて描くため、シェーダの `ln_World` と `ln_WorldIT` は単位行列です。
     * そのため、メッシュと同じ式 `normalize(mul(ln_WorldIT, float4(input.normal, 0)).xyz)` でスプライトも扱えます。
     * 2D の変換 (z 軸まわりの回転、x, y の拡大や反転、平行移動) では法線は (0, 0, 1) のままです。
     * 行列式が 0 で向きが決まらないときは (0, 0, 1) になります。
     * 接ベクトル (tangent) は (1, 0, 0, 1) で固定です。
     *
     * 蓄積されたコマンドは `endRenderPass()` 時にソート、バッチ化され、描画されます。
     *
     * @note 同一マテリアルで多数のスプライトを描画する場合は `drawMesh()` より大幅に高速です。
     *
     * @param material  使用する Material
     * @param zIndex    ソート優先度
     * @param transform ワールド変換行列
     * @param offsetX   ノードローカル空間でのスプライト位置 X (transform 適用前に加算、矩形上の pivot 位置がここに来る)
     * @param offsetY   ノードローカル空間でのスプライト位置 Y (transform 適用前に加算、矩形上の pivot 位置がここに来る)
     * @param sizeW     スプライト幅 (ローカル)
     * @param sizeH     スプライト高さ (ローカル)
     * @param pivotX    矩形上の基準点 X (0.0-1.0, 0=左, 0.5=中央, 1=右, 回転軸にもなる)
     * @param pivotY    矩形上の基準点 Y (0.0-1.0, 0=上, 0.5=中央, 1=下, 回転軸にもなる)
     * @param uvX       UV 矩形の X
     * @param uvY       UV 矩形の Y
     * @param uvW       UV 矩形の幅
     * @param uvH       UV 矩形の高さ
     * @param colorR    頂点カラー R
     * @param colorG    頂点カラー G
     * @param colorB    頂点カラー B
     * @param colorA    頂点カラー A
     */
    drawSprite(
        material: Material, zIndex: number,
        transform: Matrix4x4,
        offsetX: number, offsetY: number,
        sizeW: number, sizeH: number,
        pivotX: number, pivotY: number,
        uvX: number, uvY: number, uvW: number, uvH: number,
        colorR: number, colorG: number, colorB: number, colorA: number,
    ): void {
        if (!this._boundCtx) throw new Error("Renderer.drawSprite called outside of a render pass");
        material.ensure(this._boundCtx);
        if (material.handle === 0) {
            return;
        }
        const ptr = this._serializeMatrix(transform);
        Runtime.safeCall(() =>
            (API.LNRenderer_DrawSprite as (
                r: number, mat: number, z: number,
                t: number,
                ox: number, oy: number,
                sw: number, sh: number,
                pvx: number, pvy: number,
                ux: number, uy: number, uw: number, uh: number,
                cr: number, cg: number, cb: number, ca: number,
            ) => number)(
                this._handle, material.handle, zIndex,
                ptr,
                offsetX, offsetY,
                sizeW, sizeH,
                pivotX, pivotY,
                uvX, uvY, uvW, uvH,
                colorR, colorG, colorB, colorA,
            ));
    }

    /**
     * パーティクルのインスタンスの描画器 1 つを描く描画コマンドを内部バッファに蓄積します。
     *
     * `drawSprite` と同じくソートとバッチの対象です。
     * 粒は `endRenderPass()` 時に頂点に展開されます。(粒の数によらず FFI は 1 回)
     *
     * 四角形は粒の空間 (Y-Up) で組み立てられ、`transform` で描画先の空間へ移されます。
     * `Camera.setOrthographic2D` (Y-Down) で描くときは、y と z を反転する行列を掛けてください。
     * テクスチャ、ブレンド、照明は `material` で決まります。
     * `instance.isRendererLit(rendererIndex)` と `desc.renderers[rendererIndex]` をもとに、描画器ごと、照明の ON/OFF ごとに Material を用意してください。
     *
     * @param material      この描画器に使う Material
     * @param instance      描くインスタンス (破棄済みなら何もしない)
     * @param rendererIndex 描画器のインデックス (`desc.renderers` の位置)
     * @param zIndex        ソート優先度
     * @param transform     粒の空間から描画先の空間への変換
     */
    drawParticles(
        material: Material, instance: ParticleInstance, rendererIndex: number, zIndex: number, transform: Matrix4x4,
    ): void {
        if (!this._boundCtx) throw new Error("Renderer.drawParticles called outside of a render pass");
        if (instance.destroyed) return;
        material.ensure(this._boundCtx);
        if (material.handle === 0) {
            return;
        }
        const ptr = this._serializeMatrix(transform);
        Runtime.safeCall(() =>
            (API.LNRenderer_DrawParticles as (
                r: number, mat: number, w: number, inst: number, ri: number, z: number, t: number,
            ) => number)(
                this._handle, material.handle, instance.world.handle, instance.handle, rendererIndex, zIndex, ptr));
    }

    /**
     * NDC [-1,1]x[-1,1] を覆う矩形を指定マテリアルで描画します。(ポストプロセス用)
     * @param material 使用するマテリアル
     */
    drawScreenRect(material: Material): void {
        if (!this._boundCtx) throw new Error("Renderer.drawScreenRect called outside of a render pass");
        material.ensure(this._boundCtx);
        if (material.handle === 0) {
            return;
        }
        Runtime.safeCall(() =>
            (API.LNRenderer_DrawScreenRect as (
                r: number, mat: number,
            ) => number)(this._handle, material.handle));
    }

    override dispose(): void {
        if (this._descPtr) {
            Runtime.module._free(this._descPtr);
            this._descPtr = 0;
            this._descView = null;
        }
        if (this._transformPtr) {
            Runtime.module._free(this._transformPtr);
            this._transformPtr = 0;
            this._transformView = null;
        }
        if (this._matrixPtr) {
            Runtime.module._free(this._matrixPtr);
            this._matrixPtr = 0;
        }
        super.dispose();
    }

    //--------------------------------------------------------------------------
    // Private: RenderPassDesc を事前確保した WASM メモリへシリアライズする
    //--------------------------------------------------------------------------

    private _ensureDescBuffer(): void {
        if (!this._descPtr) {
            this._descPtr = Runtime.module._malloc(SIZEOF_RENDER_PASS_DESC);
        }
        const buf = Runtime.module.HEAPU8.buffer;
        if (!this._descView || this._descHeapBuf !== buf) {
            this._descHeapBuf = buf;
            this._descView = new DataView(buf, this._descPtr, SIZEOF_RENDER_PASS_DESC);
        }
    }

    private _ensureTransformBuffer(): void {
        if (!this._transformPtr) {
            this._transformPtr = Runtime.module._malloc(SIZEOF_TRANSFORM);
        }
        const buf = Runtime.module.HEAPU8.buffer;
        if (!this._transformView || this._transformHeapBuf !== buf) {
            this._transformHeapBuf = buf;
            this._transformView = new DataView(buf, this._transformPtr, SIZEOF_TRANSFORM);
        }
    }

    /**
     * `Matrix4x4` (列優先 float[16]) を WASM 線形メモリに書き込み、そのポインタを返します。
     */
    private _serializeMatrix(m: Matrix4x4): number {
        if (!this._matrixPtr) {
            this._matrixPtr = Runtime.module._malloc(SIZEOF_MATRIX);
        }
        // HEAPF32 はメモリ成長で差し替わるため、毎回最新を参照する
        Runtime.module.HEAPF32.set(m.m, this._matrixPtr >> 2);
        return this._matrixPtr;
    }

    /**
     * `Transform` を WASM 線形メモリに書き込み、そのポインタを返します。
     * レイアウトは `./serialize.ts` の `writeTransform` を参照してください。
     */
    private _serializeTransform(t: Transform): number {
        this._ensureTransformBuffer();
        writeTransform(this._transformView!, t);
        return this._transformPtr;
    }

    /**
     * `RenderPassDesc` を WASM 線形メモリに書き込み、そのポインタを返します。
     * レイアウトは `./serialize.ts` の `writeRenderPassDesc` を参照してください。
     * shaderPassName の文字列はここで WASM ヒープへ確保します。(解放は `beginRenderPass` の finally で行う)
     */
    private _serializeDesc(desc: RenderPassDesc): number {
        this._ensureDescBuffer();

        let strPtr = 0;
        if (desc.shaderPassName) {
            const encoder = new TextEncoder();
            const encoded = encoder.encode(desc.shaderPassName);
            strPtr = Runtime.module._malloc(encoded.length + 1);
            Runtime.module.HEAPU8.set(encoded, strPtr);
            Runtime.module.HEAPU8[strPtr + encoded.length] = 0; // ヌル終端
        }
        this._lastShaderPassNamePtr = strPtr;

        writeRenderPassDesc(this._descView!, desc, strPtr);
        return this._descPtr;
    }
}
