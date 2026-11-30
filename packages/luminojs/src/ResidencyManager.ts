import type { Handle } from "./types";

/**
 * Residency 管理の対象となるリソースです。(Texture / Mesh / Material が実装する)
 */
export interface ResidentResource {
    readonly handle: Handle;
    readonly lastUsedFrame: number;
    evict(): void;
}

/**
 * GPU にロード済みのリソースを管理し、`threshold` フレーム以上使用されなかったリソースを GPU から解放します。
 * ソースデータは JS 側に保持しているため、解放後も次の `ensure()` で再アップロードできます。
 */
export class ResidencyManager {
    private _tracked: Set<ResidentResource> = new Set();
    private _threshold = 300;

    register(r: ResidentResource): void {
        this._tracked.add(r);
    }

    unregister(r: ResidentResource): void {
        this._tracked.delete(r);
    }

    /** フレームを進めます。(GraphicsContext.beginFrame() から毎フレーム 1 回呼ぶ) */
    gc(currentFrame: number): void {
        for (const r of this._tracked) {
            if (r.handle !== 0 && currentFrame - r.lastUsedFrame > this._threshold) {
                r.evict();
            }
        }
    }

    /** 全リソースを GPU から解放します。(GraphicsContext.dispose() から呼ぶ) */
    disposeAll(): void {
        for (const r of this._tracked) {
            if (r.handle !== 0) {
                r.evict();
            }
        }
        this._tracked.clear();
    }

    /**
     * 全リソースの stale な GPU ハンドルを解放します。(デバイスロスト復旧後に呼ぶ)
     * disposeAll と異なり追跡は維持します。
     * 次の描画時の ensure() で再アップロードされます。
     */
    invalidateAll(): void {
        for (const r of this._tracked) {
            if (r.handle !== 0) {
                r.evict();
            }
        }
    }

    /** @internal デバッグとテスト用 */
    get threshold(): number { return this._threshold; }
    set threshold(v: number) { this._threshold = v; }
}
