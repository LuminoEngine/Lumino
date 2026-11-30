import { LuminoObject } from "./LuminoObject";
import type { GraphicsContext } from "./GraphicsContext";
import type { Material } from "./Material";
import type { ResidentResource } from "./ResidencyManager";
import { API, Runtime } from "./Runtime";
import { type Vertex, type SubMesh, PrimitiveTopology, SIZEOF_VERTEX, SIZEOF_SUBMESH } from "./types";

export class Mesh extends LuminoObject implements ResidentResource {
    private _vertices: Vertex[] = [];
    private _indices: Uint32Array = new Uint32Array(0);
    private _submeshes: SubMesh[] = [];
    private _materials: (Material | null)[] = [];
    private _topology = PrimitiveTopology.TriangleList;
    private _dirty = false;
    private _materialsDirty = false;
    private _lastUsedFrame = 0;
    private _isResidencyTarget = false;

    get lastUsedFrame(): number { return this._lastUsedFrame; }

    /**
     * 頂点、インデックス、サブメッシュの各データからメッシュを定義します。
     * GPU バッファは最初の描画時に作成されます。
     * @param vertices  頂点配列
     * @param indices   インデックス配列 (uint32)
     * @param submeshes サブメッシュ配列 (インデックス範囲とマテリアルスロット)
     * @param topology  プリミティブの組み立て方 (省略時は TriangleList)
     */
    static create(
        vertices: Vertex[],
        indices: Uint32Array,
        submeshes: SubMesh[],
        topology: PrimitiveTopology = PrimitiveTopology.TriangleList,
    ): Mesh {
        const mesh = new Mesh();
        mesh._topology = topology;
        mesh._vertices = vertices;
        mesh._indices = indices;
        mesh._submeshes = submeshes;
        mesh._materials = new Array(submeshes.length).fill(null);
        mesh._dirty = true;
        mesh._isResidencyTarget = true;
        return mesh;
    }

    /**
     * 指定マテリアルスロットにマテリアルを設定します。(ensure 時に C 側へ反映)
     * @param materialIndex マテリアルスロットインデックス
     * @param material      設定するマテリアル
     */
    setMaterial(materialIndex: number, material: Material): void {
        while (this._materials.length <= materialIndex) {
            this._materials.push(null);
        }
        this._materials[materialIndex] = material;
        this._materialsDirty = true;
    }

    /**
     * @internal 描画時に Renderer から呼ばれます。
     * 各バッファが未常駐ならアップロードし、続けて依存する Material を ensure してバインドします。
     */
    ensure(ctx: GraphicsContext): void {
        if (!this._isResidencyTarget) return;

        if (this._handle === 0 || this._dirty) {
            if (this._handle !== 0) {
                (API.LNObject_Release as (h: number) => number)(this._handle);
                this._handle = 0;
            }
            this._createGpuMesh(ctx);
            this._dirty = false;
            // (再) 生成後は、すべてのマテリアルバインディングを再適用する
            this._materialsDirty = true;
        }

        if (this._materialsDirty) {
            for (let i = 0; i < this._materials.length; i++) {
                const mat = this._materials[i];
                if (!mat) continue;
                mat.ensure(ctx);
                if (mat.handle === 0) {
                    continue;
                }
                Runtime.safeCall(() =>
                    (API.LNMesh_SetMaterial as (
                        mesh: number, idx: number, mat: number,
                    ) => number)(this._handle, i, mat.handle));
            }
            this._materialsDirty = false;
        }

        this._lastUsedFrame = ctx.currentFrame;
        ctx.residencyManager.register(this);
    }

    /** @internal ソースデータは保持したまま GPU メッシュを解放します。 */
    evict(): void {
        if (this._handle === 0) return;
        (API.LNObject_Release as (h: number) => number)(this._handle);
        this._handle = 0;
        // 次の ensure() で新しいメッシュにマテリアルを再バインドする
        this._materialsDirty = true;
    }

    override dispose(): void {
        if (this._isResidencyTarget) {
            this.evict();
            this._vertices = [];
            this._indices = new Uint32Array(0);
            this._submeshes = [];
            this._materials = [];
            this._isResidencyTarget = false;
        } else {
            super.dispose();
        }
    }

    //--------------------------------------------------------------------------

    private _createGpuMesh(ctx: GraphicsContext): void {
        const m = Runtime.module;
        const vertices = this._vertices;
        const indices = this._indices;
        const submeshes = this._submeshes;

        const vertBytes = vertices.length * SIZEOF_VERTEX;
        const idxBytes = indices.byteLength;
        const subBytes = submeshes.length * SIZEOF_SUBMESH;

        const vertPtr = m._malloc(vertBytes);
        const idxPtr = m._malloc(idxBytes);
        const subPtr = m._malloc(subBytes);

        try {
            // 頂点のシリアライズ (1 頂点 = float x 16 = 64 バイト)
            const vView = new DataView(m.HEAPU8.buffer, vertPtr, vertBytes);
            for (let i = 0; i < vertices.length; i++) {
                const v = vertices[i];
                const base = i * SIZEOF_VERTEX;
                vView.setFloat32(base + 0,  v.position[0], true);
                vView.setFloat32(base + 4,  v.position[1], true);
                vView.setFloat32(base + 8,  v.position[2], true);
                vView.setFloat32(base + 12, v.normal[0], true);
                vView.setFloat32(base + 16, v.normal[1], true);
                vView.setFloat32(base + 20, v.normal[2], true);
                vView.setFloat32(base + 24, v.uv[0], true);
                vView.setFloat32(base + 28, v.uv[1], true);
                vView.setFloat32(base + 32, v.color[0], true);
                vView.setFloat32(base + 36, v.color[1], true);
                vView.setFloat32(base + 40, v.color[2], true);
                vView.setFloat32(base + 44, v.color[3], true);
                vView.setFloat32(base + 48, v.tangent[0], true);
                vView.setFloat32(base + 52, v.tangent[1], true);
                vView.setFloat32(base + 56, v.tangent[2], true);
                vView.setFloat32(base + 60, v.tangent[3], true);
            }

            // インデックスのコピー
            m.HEAPU8.set(new Uint8Array(indices.buffer, indices.byteOffset, idxBytes), idxPtr);

            // サブメッシュのシリアライズ (1 つ = uint32 x 3 = 12 バイト)
            const sView = new DataView(m.HEAPU8.buffer, subPtr, subBytes);
            for (let i = 0; i < submeshes.length; i++) {
                const s = submeshes[i];
                const base = i * SIZEOF_SUBMESH;
                sView.setUint32(base + 0, s.indexOffset, true);
                sView.setUint32(base + 4, s.indexCount, true);
                sView.setUint32(base + 8, s.materialIndex, true);
            }

            const handle = Runtime.safeCallWithReturnHandle((out) =>
                (API.LNMesh_CreateWithTopology as (
                    ctx: number,
                    verts: number, vertCount: number,
                    idx: number, idxCount: number,
                    subs: number, subCount: number,
                    topology: number,
                    out: number,
                ) => number)(
                    ctx.handle,
                    vertPtr, vertices.length,
                    idxPtr, indices.length,
                    subPtr, submeshes.length,
                    this._topology,
                    out,
                ));

            this._setHandle(handle, true);
        } finally {
            m._free(subPtr);
            m._free(idxPtr);
            m._free(vertPtr);
        }
    }
}
