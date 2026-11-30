#pragma once
#include "../Common.hpp"
#include "Vertex.hpp"
#include "Transform.hpp"
#include "Mesh.hpp"

namespace ln {

class GraphicsContext;
class Renderer;
class Material;
class ParticleWorld;

//------------------------------------------------------------------------------
// DrawCommand
//------------------------------------------------------------------------------

enum class DrawCommandType : uint8_t {
    Sprite,
    SubMesh,
    /** パーティクルの描画器 1 つ (スプライトと同じグループで、粒の数だけ四角形に展開する) */
    Particles,
};

// 同一 zIndex 内の二次ソート方法 (zIndex は常に主キー)
//   Stable      : 投入順 (既定)
//   FrontToBack : ビュー平面からの距離が小さい順 (不透明の overdraw 削減向け)
//   BackToFront : ビュー平面からの距離が大きい順 (半透明の合成向け)
// 距離はビュー空間 Z なので、Perspective / Orthographic の両方で機能する
enum class SortMode : uint8_t {
    Stable,
    FrontToBack,
    BackToFront,
};

struct DrawCommand {
    DrawCommand()
        : type(DrawCommandType::Sprite), zIndex(0), material(nullptr), sequence(0),
          viewDepth(0.0f) {
        std::memset(&sprite, 0, sizeof(sprite));
    }
    ~DrawCommand() = default;
    DrawCommand(const DrawCommand& o) { std::memcpy(static_cast<void*>(this), &o, sizeof(*this)); }
    DrawCommand& operator=(const DrawCommand& o) { std::memcpy(static_cast<void*>(this), &o, sizeof(*this)); return *this; }

    DrawCommandType type;
    int32_t zIndex;          // ユーザー指定のソート優先度
    Material* material;  // ソートキー兼描画マテリアル
    uint32_t sequence;   // レンダーパス内での投入順 (ソートの同順位を決める)
    float viewDepth;     // ビュー平面からの距離 (深度ソート時に flush() が算出する)

    // Sprite
    struct SpriteData {
        Vector2 offset;     // ノードローカル空間でのスプライト位置 (transform 適用前に加算)
        Vector2 size;
        Vector2 pivot;      // 矩形上の基準点 ((0,0)=左上, (0.5,0.5)=中央, (1,1)=右下)
        Vector2 uvOffset;
        Vector2 uvSize;
        Color   color;
        Matrix4x4 transform; // ワールド変換
    };

    // SubMesh
    struct SubMeshData {
        Mesh*     mesh;
        uint32_t       submeshIndex;
        Transform transform;
    };

    // Particles
    struct ParticlesData {
        ParticleWorld* world; // 非所有。レンダーパスの終わりまで生きている必要がある
        uint32_t instance;
        uint32_t rendererIndex;
        Matrix4x4 transform;  // 粒の空間からワールドへの変換
    };

    union {
        SpriteData  sprite;
        SubMeshData submesh;
        ParticlesData particles;
    };

    // 64 ビット整数にパックしたソートキー
    uint64_t sortKey() const;
};

//------------------------------------------------------------------------------
// DrawCommandBuffer
//------------------------------------------------------------------------------

class DrawCommandBuffer {
public:
    void clear();

    // ローカル矩形 (size + pivot) を offset だけずらし、transform でワールド空間へ配置する
    // world = transform * (localCorner + offset)
    void drawSprite(Material* material, int32_t zIndex,
                    const Matrix4x4& transform, const Vector2& offset,
                    const Vector2& size, const Vector2& pivot,
                    const Vector2& uvOffset, const Vector2& uvSize,
                    const Color& color);

    // パーティクルのインスタンスの描画器 1 つを描く (粒は flush 時に ParticleWorld から読む)
    void drawParticles(Material* material, int32_t zIndex, ParticleWorld* world,
                       uint32_t instance, uint32_t rendererIndex, const Matrix4x4& transform);

    // サブメッシュ単位 (1 コマンド = 1 マテリアル)
    void drawSubMesh(Mesh* mesh, uint32_t submeshIndex, Material* material,
                     const Transform& transform, int32_t zIndex);

    // 全サブメッシュを個別のコマンドに展開する
    void drawMesh(Mesh* mesh, const Transform& transform, int32_t zIndex);

    const std::vector<DrawCommand>& commands() const { return m_commands; }
    std::vector<DrawCommand>& commands() { return m_commands; }

private:
    std::vector<DrawCommand> m_commands;
};

//------------------------------------------------------------------------------
// SpriteMeshPool
//------------------------------------------------------------------------------

// フレームごとのスプライト DynamicMesh のプール (バンプアロケータ)
//
// 描画コマンドは submit 時にまとめて実行される
// フラッシュ間で 1 つのバッファを共有すると、すべての描画が最後のフラッシュのデータを読んでしまう
// そのため各フラッシュには別のスロット (別のバッファ) を渡す
// writeBuffer は前フレームの submit の後に順序付けられるため、次のフレームでの再利用は安全
//
// 単体テストできるよう GPU は使わない
// メッシュの作成は呼び出し側 (BatchProcessor) が行う
class SpriteMeshPool {
public:
    struct Slot {
        Ref<Mesh> mesh;
        uint32_t  capacity = 0; // 容量 (スプライト数)
    };

    // フレームごとのカーソルを巻き戻す (確保済みのスロットは保持する)
    void resetFrame() { m_cursor = 0; }

    // フラッシュ用に次のスロットを予約し、カーソルを進める
    // 返されるスロットインデックスは現在のフレーム内で一意
    // スロットのメッシュは null や容量不足のことがあるため、呼び出し側が slotAt() を調べて確保する
    uint32_t acquireSlot();

    // 容量 current のスロットが count 個のスプライトを保持するために確保すべき容量
    // 256 スプライトを基準に倍々に増やす
    static uint32_t growCapacity(uint32_t current, uint32_t count);

    Slot& slotAt(uint32_t index) { return m_slots[index]; }
    uint32_t slotCount() const { return static_cast<uint32_t>(m_slots.size()); }
    uint32_t frameCursor() const { return m_cursor; }

private:
    std::vector<Slot> m_slots;
    uint32_t m_cursor = 0;
};

//------------------------------------------------------------------------------
// BatchProcessor
//------------------------------------------------------------------------------

class BatchProcessor {
public:
    static Result<std::unique_ptr<BatchProcessor>> create(GraphicsContext* ctx);

    // 全コマンドをソートし、バッチ化して描画する
    // viewMatrix は深度ソート時にビュー空間 Z を算出するために使う
    Result<void> flush(Renderer* renderer, DrawCommandBuffer* commandBuffer,
                       const Matrix4x4& viewMatrix, SortMode sortMode);

    // フレームごとのスプライトメッシュプールを巻き戻す (各フレームの開始時に 1 回呼ぶ)
    void resetFrame() { m_spritePool.resetFrame(); }

    // mode に応じて並べ替える (テスト用に公開)
    // 深度ソートでは各コマンドの viewDepth が設定済みである必要がある
    static void sortCommands(std::vector<DrawCommand>& commands,
                             SortMode mode = SortMode::Stable);

    // スプライトの頂点の法線 (ワールド座標) を求める (テスト用に公開)
    // ローカルの法線 (0, 0, 1) を transform の左上 3x3 の逆転置で変換し、正規化する
    // 行列式が 0 で向きが決まらないときは (0, 0, 1) を返す
    static Vector3 spriteNormal(const Matrix4x4& transform);

private:
    BatchProcessor() = default;

    Result<void> flushSpriteGroup(Renderer* renderer, const DrawCommand* begin, uint32_t count);
    static void writeSpriteQuad(const DrawCommand::SpriteData& sprite, bool layout2D, Vertex* out);
    Result<void> flushSubMeshGroup(Renderer* renderer, const DrawCommand* begin, uint32_t count);

    // フレームごとのスプライト DynamicMesh のバンプアロケータ (フラッシュごとに 1 スロット)
    SpriteMeshPool m_spritePool;

    // CPU 側のステージングバッファ
    std::vector<Vertex>  m_vertexStaging;
    std::vector<uint32_t>     m_indexStaging;
    std::vector<SubMesh> m_submeshStaging;
    std::vector<Material*> m_materialStaging;

    GraphicsContext* m_ctx = nullptr;
};

} // namespace ln
