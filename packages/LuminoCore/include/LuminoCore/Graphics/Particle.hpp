#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "Vertex.hpp"
#include "Transform.hpp"
#include <LuminoC/lumino_types.h>

namespace ln {

//------------------------------------------------------------------------------
// 定義 (ParticleEffectDesc)
//
// JSON の検証と既定値の補完は luminojs が行う
// ここにあるのは、luminojs がバイナリに変換したものを読み込んだ結果
// 座標系は Y-Up の右手系、角度は反時計回りが正
//------------------------------------------------------------------------------

/** カーブの LUT の点数 */
constexpr int kParticleCurveSamples = 64;

/** 公開パラメータのスロット数 */
constexpr int kParticleParamSlots = 8;

/** カーブの横軸 */
enum class ParticleCurveDomain : uint32_t {
    /** 寿命の割合 (0 - 1, 寿命の無い粒では 0) */
    Life = 0,
    /** 粒が生まれてからの秒数 */
    Age = 1,
    /** エミッタの経過秒数 */
    EmitterTime = 2,
};

/**
 * 折れ線を LUT にしたカーブです。
 * 横軸の範囲 [t0, t1] を等間隔に kParticleCurveSamples 点で持ちます。
 * 範囲の外は端の値が続くものとして扱います。
 */
struct ParticleCurve {
    ParticleCurveDomain domain = ParticleCurveDomain::Life;
    float t0 = 0.0f;
    float t1 = 1.0f;
    /** 値の LUT */
    std::array<float, kParticleCurveSamples> values{};
    /** values を t0 から積分した LUT (速度のカーブから変位を求めるのに使う) */
    std::array<float, kParticleCurveSamples> integral{};

    /** 一定値のカーブを作ります。 */
    static ParticleCurve constant(float value, ParticleCurveDomain domain = ParticleCurveDomain::Life);
    /** 折れ線のキー [(t, v), ...] から LUT を作ります。(キーは t の昇順) */
    static ParticleCurve fromKeys(const std::vector<Vector2>& keys, ParticleCurveDomain domain);

    float evaluate(float t) const;
    /** t0 から t までの積分を求めます。(範囲の外は端の値で延長する) */
    float integrate(float t) const;
    /** values から integral を作り直します。 */
    void buildIntegral();
};

/** 乱数の取り方 (旧 Lumino の ParticleRandomSource) */
enum class ParticleRandomSource : uint32_t {
    /** プロパティごとに独立した乱数 */
    Self = 0,
    /** 粒ごとに 1 つの基準の乱数 (base を指定したプロパティ同士が連動する) */
    Base = 1,
    /** 基準の乱数を逆向きに使う (基準が大きいほど範囲の下端に寄る) */
    BaseInverse = 2,
};

/** スカラー値 (Constant / Range / Curve / RangeCurve) */
struct ParticleScalar {
    enum class Kind : uint32_t { None = 0, Constant = 1, Range = 2, Curve = 3, RangeCurve = 4 };
    Kind kind = Kind::None;
    ParticleRandomSource source = ParticleRandomSource::Self;
    float a = 0.0f;
    float b = 0.0f;
    /** Curve / RangeCurve のカーブ (ParticleEffectDesc::curves のインデックス) */
    int32_t curveA = -1;
    int32_t curveB = -1;

    bool enabled() const { return kind != Kind::None; }
    static ParticleScalar constant(float v) { ParticleScalar s; s.kind = Kind::Constant; s.a = s.b = v; return s; }
    static ParticleScalar range(float a, float b, ParticleRandomSource source = ParticleRandomSource::Self) {
        ParticleScalar s; s.kind = Kind::Range; s.a = a; s.b = b; s.source = source; return s;
    }
    static ParticleScalar curve(int32_t index) { ParticleScalar s; s.kind = Kind::Curve; s.curveA = index; return s; }
};

/** 色の値 (Constant / Range / Gradient / RandomFromGradient) */
struct ParticleColorValue {
    enum class Kind : uint32_t { None = 0, Constant = 1, Range = 2, Gradient = 3, RandomFromGradient = 4 };
    Kind kind = Kind::None;
    ParticleRandomSource source = ParticleRandomSource::Self;
    Color a = Color::white();
    Color b = Color::white();
    /** Gradient / RandomFromGradient の LUT (ParticleEffectDesc::gradients のインデックス, 横軸は 0 - 1) */
    int32_t gradient = -1;

    bool enabled() const { return kind != Kind::None; }
};

/** 色のグラデーションの LUT */
using ParticleGradient = std::array<Color, kParticleCurveSamples>;

enum class ParticleSimulationSpace : uint32_t { World = 0, Local = 1 };
enum class ParticleSpawnMode : uint32_t { None = 0, Rate = 1, Fill = 2 };
enum class ParticleShapeType : uint32_t { Point = 0, Circle = 1, Box = 2, CameraRect = 3 };
/** 放出に使うカメラ矩形の辺 */
enum class ParticleRegion : uint32_t { All = 0, PlusX = 1, MinusX = 2, PlusY = 3, MinusY = 4 };
enum class ParticleForceType : uint32_t { Constant = 0, Random = 1 };
enum class ParticleWave : uint32_t { Sin = 0, Triangle = 1 };
enum class ParticleAlign : uint32_t { None = 0, Velocity = 1 };
enum class ParticleFlipbookMode : uint32_t { Lifetime = 0, Fps = 1 };
enum class ParticleProjection : uint32_t { Ortho = 0, Perspective = 1 };

/** kill.outsideCamera の辺のビット */
enum ParticleEdgeBits : uint32_t {
    kParticleEdgePlusX = 0x1,
    kParticleEdgeMinusX = 0x2,
    kParticleEdgePlusY = 0x4,
    kParticleEdgeMinusY = 0x8,
};

struct ParticleBurst {
    float time = 0.0f;
    ParticleScalar count = ParticleScalar::constant(1);
    ParticleScalar interval = ParticleScalar::constant(1);
    /** 回数 (0 は無限) */
    uint32_t cycles = 1;
};

struct ParticleForce {
    ParticleForceType type = ParticleForceType::Constant;
    /** Constant: 加速度, Random: 加速度の範囲の下端 */
    Vector3 a;
    /** Random: 加速度の範囲の上端 */
    Vector3 b;
    /** Constant: 加速度に足す公開パラメータのスロット (-1 で無し) */
    int32_t paramSlot = -1;
};

/** 描画器 (renderer: sprite) の設定 */
struct ParticleRendererDesc {
    /** この描画器が描くエミッタのインデックス */
    uint32_t emitterIndex = 0;
    Vector2 pivot{0.5f, 0.5f};
    ParticleAlign align = ParticleAlign::None;
    /** align が velocity のときの進行方向の長さ (大きさ * lengthScale + 速さ * speedScale) */
    float speedScale = 0.0f;
    float lengthScale = 1.0f;
    bool flipbook = false;
    uint32_t cols = 1;
    uint32_t rows = 1;
    uint32_t frameStart = 0;
    uint32_t frameEnd = 0;
    ParticleFlipbookMode flipbookMode = ParticleFlipbookMode::Lifetime;
    float cycles = 1.0f;
    float fps = 10.0f;
    bool randomStart = false;
    bool pixelSnap = false;
    ParticleProjection projection = ParticleProjection::Ortho;
    float focalLength = 1000.0f;
    /** 奥から手前の順に並べ替えて描くかどうか (perspective のときだけ効く) */
    bool sortByDepth = false;
    /** テクスチャ全体の大きさ (px, コマ 1 つ分が大きさ 1 になる) */
    Vector2 textureSize{1.0f, 1.0f};
};

/** エミッタの定義 */
struct ParticleEmitterDesc {
    uint32_t capacity = 0;
    ParticleSimulationSpace simulationSpace = ParticleSimulationSpace::World;

    ParticleSpawnMode spawnMode = ParticleSpawnMode::None;
    ParticleScalar rate;
    /** fill のときの 1 秒あたりの上限 (0 で無制限) */
    float maxPerSecond = 0.0f;
    std::vector<ParticleBurst> bursts;

    ParticleShapeType shapeType = ParticleShapeType::Point;
    Vector3 shapeOffset;
    float shapeRadius = 0.0f;
    Vector3 shapeSize;
    ParticleRegion region = ParticleRegion::All;
    float band = 1.0f;
    float shapeMargin = 0.0f;
    Vector2 zRange;

    /** None なら寿命は無限 (kill で消す) */
    ParticleScalar lifetime;
    ParticleScalar size = ParticleScalar::constant(1);
    /** 度 (X, Y, Z の順。Z, X, Y の順に回す) */
    ParticleScalar rotation[3];
    ParticleColorValue color;
    ParticleScalar velocity[3];
    /** 度/秒 (X, Y, Z の順) */
    ParticleScalar angularVelocity[3];

    std::vector<ParticleForce> forces;
    ParticleScalar velocityOverLife[3];

    bool sway = false;
    uint32_t swayAxis = 0;
    ParticleWave swayWave = ParticleWave::Sin;
    ParticleScalar swayAmplitude;
    ParticleScalar swayPeriod = ParticleScalar::constant(1);

    bool limitSpeed = false;
    ParticleScalar limitSpeedMax;
    float limitSpeedDampen = 1.0f;

    ParticleScalar sizeOverLife;
    ParticleScalar alphaOverLife;
    ParticleColorValue colorOverLife;

    bool killOutsideCamera = false;
    uint32_t killEdges = 0;
    float killMargin = 0.0f;
};

/**
 * パーティクルエフェクトの定義です。
 *
 * GPU リソースを持たない CPU 側のデータです。
 * Material は描画時に Renderer::drawParticles で描画器ごとに渡します。
 */
class ParticleEffectDesc : public Object {
public:
    std::vector<ParticleEmitterDesc> emitters;
    /** 全エミッタの描画器 (エミッタの順) */
    std::vector<ParticleRendererDesc> renderers;
    std::vector<ParticleCurve> curves;
    std::vector<ParticleGradient> gradients;
    /** 公開パラメータの既定値 (スロット順) */
    std::array<Vector4, kParticleParamSlots> paramDefaults{};

    static Ref<ParticleEffectDesc> create();

    /**
     * luminojs の compileParticleEffect が出力したバイナリを読み込みます。
     * ファイル形式としての互換性は保証しません。(LNParticleEffectDesc_CreateFromBinary と同じ)
     */
    static Result<Ref<ParticleEffectDesc>> createFromBinary(const void* data, size_t size);

    /** カーブを追加してインデックスを返します。(C++ から定義を組み立てるとき用) */
    int32_t addCurve(const ParticleCurve& curve);

private:
    ParticleEffectDesc() = default;
};

//------------------------------------------------------------------------------
// ParticleWorld
//------------------------------------------------------------------------------

/**
 * パーティクルのインスタンスを固定容量で管理し、固定ステップでシミュレーションします。
 *
 * 操作はすべて submit() に渡すコマンドバッファ (LNParticleCommand) で行います。
 * 乱数は状態を持たないハッシュなので、同じシードと同じコマンド列なら同じ結果になります。
 */
class ParticleWorld : public Object {
public:
    static Result<Ref<ParticleWorld>> create(const LNParticleWorldSettings& settings);

    /** コマンドバッファを処理します。(不正なコマンドがあると、そこで止めてエラーを返す) */
    Result<void> submit(const void* commands, size_t size);

    /** 経過秒数を渡して、固定ステップの倍数だけ進めます。(1 回で最大 4 ステップ) */
    void update(float elapsedSeconds);

    const LNParticleWorldSharedState& sharedState() const { return m_sharedState; }

    /** Spawn コマンドの desc ハンドルから ParticleEffectDesc を引くコールバックです。(既定は ObjectRegistry) */
    using DescResolver = std::function<ParticleEffectDesc*(uint32_t handle)>;
    void setDescResolver(DescResolver resolver) { m_descResolver = std::move(resolver); }

    /** インスタンスの生きている粒の数を取得します。(存在しなければ 0) */
    uint32_t particleCount(uint32_t instance) const;

    /**
     * インスタンスの状態のハッシュを取得します。(決定論のテスト用)
     * 位置を 1/1024 px に量子化してから求めるので、浮動小数の細かな違いでは変わりません。
     */
    uint32_t stateHash(uint32_t instance) const;

    /** instance の描画器 rendererIndex が描く粒の数 (四角形の数) を取得します。 */
    uint32_t quadCount(uint32_t instance, uint32_t rendererIndex) const;

    /**
     * instance の描画器 rendererIndex の粒を、四角形 1 つにつき 4 頂点で書き出します。
     * 頂点の並びは左上、右上、左下、右下です。
     * 位置は transform を掛けたワールド座標です。
     * @return 書いた四角形の数 (maxQuads 以下)
     */
    uint32_t writeQuads(uint32_t instance, uint32_t rendererIndex, const Matrix4x4& transform,
                        Vertex* out, uint32_t maxQuads);

private:
    ParticleWorld() = default;

    struct EmitterState;
    struct Instance;

    Instance* findInstance(uint32_t handle);
    const Instance* findInstance(uint32_t handle) const;
    void destroyInstance(Instance& inst, uint32_t flags);
    void stepInstance(Instance& inst, float dt, const Vector3& emitterFrom, const Vector3& emitterTo);
    void stepEmitter(Instance& inst, uint32_t emitterIndex, float dt, const Vector3& emitterFrom, const Vector3& emitterTo);
    void prewarm(Instance& inst, float seconds);
    void refreshSharedState();
    float perspectiveFocal(const ParticleEffectDesc& desc, uint32_t emitterIndex) const;

    uint32_t m_maxParticles = 0;
    float m_stepDt = 1.0f / 60.0f;
    uint32_t m_reservedParticles = 0;
    /** カメラ矩形 (x, y は左下) */
    float m_camera[4] = {0, 0, 0, 0};

    std::vector<std::unique_ptr<Instance>> m_instances;
    std::vector<LNParticleInstanceState> m_states;
    LNParticleWorldSharedState m_sharedState{};
    DescResolver m_descResolver;
};

} // namespace ln
