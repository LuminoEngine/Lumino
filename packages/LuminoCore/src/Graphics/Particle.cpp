#include <LuminoCore/Graphics/Particle.hpp>
#include <LuminoCore/Graphics/Batch.hpp>
#include <LuminoCore/CoreInstance.hpp>
#include <LuminoCore/Runtime/ObjectRegistry.hpp>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace ln {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr uint32_t kMaxStepsPerUpdate = 4;
constexpr float kPrewarmHz = 10.0f;
constexpr uint32_t kMaxBurstsPerStep = 64;
/** 1 エミッタの capacity の上限 (不正なバイナリで巨大な確保をしないため) */
constexpr uint32_t kMaxEmitterCapacity = 1u << 20;

//------------------------------------------------------------------------------
// 乱数 (状態を持たないハッシュ)
//------------------------------------------------------------------------------

uint32_t pcg(uint32_t v) {
    uint32_t state = v * 747796405u + 2891336453u;
    uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

uint32_t hash4(uint32_t seed, uint32_t emitter, uint32_t pid, uint32_t stream) {
    return pcg(seed ^ pcg(emitter ^ pcg(pid ^ pcg(stream))));
}

float toUnit(uint32_t h) {
    return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

/**
 * 属性ごとの乱数の系列
 * 途中に値を足すと既存の属性の乱数が変わるため、新しい属性は末尾に足すこと。
 */
enum Stream : uint32_t {
    kStreamBase = 1,
    kStreamLifetime,
    kStreamSize,
    kStreamRotation,
    kStreamColor,
    kStreamVelX,
    kStreamVelY,
    kStreamVelZ,
    kStreamAngularVelocity,
    kStreamShape0,
    kStreamShape1,
    kStreamShape2,
    kStreamVolX,
    kStreamVolY,
    kStreamVolZ,
    kStreamSwayAmplitude,
    kStreamSwayPeriod,
    kStreamSwayPhase,
    kStreamLimitSpeed,
    kStreamFlipbook,
    kStreamSizeOverLife,
    kStreamAlphaOverLife,
    kStreamRate,
    kStreamRotationX,
    kStreamRotationY,
    kStreamAngularVelocityX,
    kStreamAngularVelocityY,
    kStreamForce = 0x100,
    kStreamBurstCount = 0x200,
    kStreamBurstInterval = 0x300,
};

/** 回転の軸 (X, Y, Z) ごとの乱数の系列 (Z は 2D の回転と同じ系列を使う) */
constexpr uint32_t kRotationStreams[3] = {kStreamRotationX, kStreamRotationY, kStreamRotation};
constexpr uint32_t kAngularVelocityStreams[3] = {kStreamAngularVelocityX, kStreamAngularVelocityY, kStreamAngularVelocity};

/** 1 つの粒の乱数 */
struct ParticleRandom {
    uint32_t seed;
    uint32_t emitter;
    uint32_t pid;

    float operator()(uint32_t stream) const { return toUnit(hash4(seed, emitter, pid, stream)); }

    /** source に従って、Range の位置 (0 - 1) を返します。 */
    float pick(ParticleRandomSource source, uint32_t stream) const {
        switch (source) {
            case ParticleRandomSource::Base: return (*this)(kStreamBase);
            case ParticleRandomSource::BaseInverse: return 1.0f - (*this)(kStreamBase);
            default: return (*this)(stream);
        }
    }
};

/** カーブの横軸の値を返します。 */
struct CurveTimes {
    float life = 0.0f;
    float age = 0.0f;
    float emitterTime = 0.0f;

    float of(ParticleCurveDomain domain) const {
        switch (domain) {
            case ParticleCurveDomain::Age: return age;
            case ParticleCurveDomain::EmitterTime: return emitterTime;
            default: return life;
        }
    }
};

float lerp(float a, float b, float t) { return a + (b - a) * t; }

Vector3 lerp(const Vector3& a, const Vector3& b, float t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}

Color mul(const Color& a, const Color& b) { return {a.r * b.r, a.g * b.g, a.b * b.b, a.a * b.a}; }

Color lerpColor(const Color& a, const Color& b, float t) {
    return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t), lerp(a.a, b.a, t)};
}

float evalScalar(const ParticleEffectDesc& desc, const ParticleScalar& s, const CurveTimes& times, float r, float fallback) {
    switch (s.kind) {
        case ParticleScalar::Kind::Constant: return s.a;
        case ParticleScalar::Kind::Range: return lerp(s.a, s.b, r);
        case ParticleScalar::Kind::Curve: {
            const auto& c = desc.curves[s.curveA];
            return c.evaluate(times.of(c.domain));
        }
        case ParticleScalar::Kind::RangeCurve: {
            const auto& ca = desc.curves[s.curveA];
            const auto& cb = desc.curves[s.curveB];
            return lerp(ca.evaluate(times.of(ca.domain)), cb.evaluate(times.of(cb.domain)), r);
        }
        default: return fallback;
    }
}

Color sampleGradient(const ParticleGradient& g, float t) {
    t = std::clamp(t, 0.0f, 1.0f) * (kParticleCurveSamples - 1);
    int i = std::min(static_cast<int>(t), kParticleCurveSamples - 2);
    return lerpColor(g[i], g[i + 1], t - static_cast<float>(i));
}

Color evalColor(const ParticleEffectDesc& desc, const ParticleColorValue& c, float life, float r) {
    switch (c.kind) {
        case ParticleColorValue::Kind::Constant: return c.a;
        case ParticleColorValue::Kind::Range: return lerpColor(c.a, c.b, r);
        case ParticleColorValue::Kind::Gradient: return sampleGradient(desc.gradients[c.gradient], life);
        case ParticleColorValue::Kind::RandomFromGradient: return sampleGradient(desc.gradients[c.gradient], r);
        default: return Color::white();
    }
}

/** 速度の値から、age が a0 から a1 に進む間の変位を求めます。(velocityOverLife 用) */
float displacement(const ParticleEffectDesc& desc, const ParticleScalar& s, float a0, float a1, float life,
                   float emitterTime, float r) {
    const float dt = a1 - a0;
    auto curveDisp = [&](const ParticleCurve& c) {
        switch (c.domain) {
            case ParticleCurveDomain::Age: return c.integrate(a1) - c.integrate(a0);
            case ParticleCurveDomain::EmitterTime: return c.evaluate(emitterTime) * dt;
            default:
                if (life > 0.0f) {
                    return (c.integrate(a1 / life) - c.integrate(a0 / life)) * life;
                }
                return c.evaluate(0.0f) * dt;
        }
    };
    switch (s.kind) {
        case ParticleScalar::Kind::Constant: return s.a * dt;
        case ParticleScalar::Kind::Range: return lerp(s.a, s.b, r) * dt;
        case ParticleScalar::Kind::Curve: return curveDisp(desc.curves[s.curveA]);
        case ParticleScalar::Kind::RangeCurve:
            return lerp(curveDisp(desc.curves[s.curveA]), curveDisp(desc.curves[s.curveB]), r);
        default: return 0.0f;
    }
}

/** -1 - 1 の波形を返します。(x は周期 1) */
float wave(ParticleWave w, float x) {
    if (w == ParticleWave::Triangle) {
        float f = x + 0.25f;
        f -= std::floor(f);
        return 4.0f * std::abs(f - 0.5f) - 1.0f;
    }
    return std::sin(2.0f * kPi * x);
}

Vector3 rotate(const Quaternion& q, const Vector3& v) {
    return Matrix4x4::fromQuaternion(q).transformCoord(v);
}

//------------------------------------------------------------------------------
// バイナリの読み込み
//------------------------------------------------------------------------------

constexpr uint32_t kBinaryMagic = 0x45504E4C; // "LNPE"
constexpr uint32_t kBinaryVersion = 1;

class BinaryReader {
public:
    BinaryReader(const void* data, size_t size)
        : m_data(static_cast<const uint8_t*>(data)), m_size(size) {}

    bool ok() const { return m_ok; }
    bool atEnd() const { return m_pos == m_size; }

    uint32_t u32() {
        if (!m_ok || m_pos + 4 > m_size) {
            m_ok = false;
            return 0;
        }
        uint32_t v = static_cast<uint32_t>(m_data[m_pos]) | (static_cast<uint32_t>(m_data[m_pos + 1]) << 8) |
                     (static_cast<uint32_t>(m_data[m_pos + 2]) << 16) | (static_cast<uint32_t>(m_data[m_pos + 3]) << 24);
        m_pos += 4;
        return v;
    }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    float f32() {
        uint32_t v = u32();
        float f;
        std::memcpy(&f, &v, 4);
        if (!std::isfinite(f)) {
            m_ok = false;
        }
        return f;
    }
    Vector3 vec3() {
        float x = f32();
        float y = f32();
        float z = f32();
        return {x, y, z};
    }
    Color color() {
        float r = f32();
        float g = f32();
        float b = f32();
        float a = f32();
        return {r, g, b, a};
    }

    /** max 未満の列挙値を読みます。(範囲外なら失敗) */
    template <typename E>
    E enumValue(uint32_t max) {
        uint32_t v = u32();
        if (v >= max) {
            m_ok = false;
        }
        return static_cast<E>(v < max ? v : 0);
    }

    /** count 以下の個数を読みます。 */
    uint32_t count(uint32_t max) {
        uint32_t v = u32();
        if (v > max) {
            m_ok = false;
            return 0;
        }
        return v;
    }

    void fail() { m_ok = false; }

private:
    const uint8_t* m_data;
    size_t m_size;
    size_t m_pos = 0;
    bool m_ok = true;
};

ParticleScalar readScalar(BinaryReader& r, const ParticleEffectDesc& desc) {
    ParticleScalar s;
    s.kind = r.enumValue<ParticleScalar::Kind>(5);
    s.source = r.enumValue<ParticleRandomSource>(3);
    s.a = r.f32();
    s.b = r.f32();
    s.curveA = r.i32();
    s.curveB = r.i32();
    const int32_t curveCount = static_cast<int32_t>(desc.curves.size());
    auto validCurve = [&](int32_t i) { return i >= 0 && i < curveCount; };
    if (s.kind == ParticleScalar::Kind::Curve && !validCurve(s.curveA)) {
        r.fail();
    }
    if (s.kind == ParticleScalar::Kind::RangeCurve && (!validCurve(s.curveA) || !validCurve(s.curveB))) {
        r.fail();
    }
    return s;
}

ParticleColorValue readColor(BinaryReader& r, const ParticleEffectDesc& desc) {
    ParticleColorValue c;
    c.kind = r.enumValue<ParticleColorValue::Kind>(5);
    c.source = r.enumValue<ParticleRandomSource>(3);
    c.a = r.color();
    c.b = r.color();
    c.gradient = r.i32();
    const bool usesGradient =
        c.kind == ParticleColorValue::Kind::Gradient || c.kind == ParticleColorValue::Kind::RandomFromGradient;
    if (usesGradient && (c.gradient < 0 || c.gradient >= static_cast<int32_t>(desc.gradients.size()))) {
        r.fail();
    }
    return c;
}

} // namespace

//------------------------------------------------------------------------------
// ParticleCurve
//------------------------------------------------------------------------------

ParticleCurve ParticleCurve::constant(float value, ParticleCurveDomain domain) {
    ParticleCurve c;
    c.domain = domain;
    c.values.fill(value);
    c.buildIntegral();
    return c;
}

ParticleCurve ParticleCurve::fromKeys(const std::vector<Vector2>& keys, ParticleCurveDomain domain) {
    ParticleCurve c;
    c.domain = domain;
    if (keys.empty()) {
        c.buildIntegral();
        return c;
    }
    c.t0 = keys.front().x;
    c.t1 = keys.back().x;
    for (int i = 0; i < kParticleCurveSamples; ++i) {
        float t = c.t1 > c.t0 ? lerp(c.t0, c.t1, static_cast<float>(i) / (kParticleCurveSamples - 1)) : c.t0;
        size_t k = 0;
        while (k + 1 < keys.size() && keys[k + 1].x < t) {
            ++k;
        }
        if (k + 1 >= keys.size() || t <= keys[k].x) {
            c.values[i] = t <= keys[k].x ? keys[k].y : keys.back().y;
        } else {
            const auto& a = keys[k];
            const auto& b = keys[k + 1];
            float span = b.x - a.x;
            c.values[i] = span > 0.0f ? lerp(a.y, b.y, (t - a.x) / span) : b.y;
        }
    }
    c.buildIntegral();
    return c;
}

float ParticleCurve::evaluate(float t) const {
    if (!(t1 > t0)) return values[0];
    float x = (t - t0) / (t1 - t0);
    if (x <= 0.0f) return values[0];
    if (x >= 1.0f) return values[kParticleCurveSamples - 1];
    x *= (kParticleCurveSamples - 1);
    int i = std::min(static_cast<int>(x), kParticleCurveSamples - 2);
    return lerp(values[i], values[i + 1], x - static_cast<float>(i));
}

float ParticleCurve::integrate(float t) const {
    if (!(t1 > t0)) return values[0] * (t - t0);
    if (t <= t0) return values[0] * (t - t0);
    if (t >= t1) return integral[kParticleCurveSamples - 1] + values[kParticleCurveSamples - 1] * (t - t1);
    const float step = (t1 - t0) / (kParticleCurveSamples - 1);
    float x = (t - t0) / step;
    int i = std::min(static_cast<int>(x), kParticleCurveSamples - 2);
    // 区間内は折れ線なので、台形で厳密に積分できる
    float u = (t - t0) - static_cast<float>(i) * step;
    float vu = lerp(values[i], values[i + 1], u / step);
    return integral[i] + (values[i] + vu) * 0.5f * u;
}

void ParticleCurve::buildIntegral() {
    const float step = (t1 - t0) / (kParticleCurveSamples - 1);
    integral[0] = 0.0f;
    for (int i = 1; i < kParticleCurveSamples; ++i) {
        integral[i] = integral[i - 1] + (values[i - 1] + values[i]) * 0.5f * step;
    }
}

//------------------------------------------------------------------------------
// ParticleEffectDesc
//------------------------------------------------------------------------------

Ref<ParticleEffectDesc> ParticleEffectDesc::create() {
    return Ref<ParticleEffectDesc>::adopt(new ParticleEffectDesc());
}

int32_t ParticleEffectDesc::addCurve(const ParticleCurve& curve) {
    curves.push_back(curve);
    return static_cast<int32_t>(curves.size() - 1);
}

/*
 * バイナリの形式 (luminojs の ParticleEffect.ts の writeBinary と対応させること)
 * すべてリトルエンディアンの 4 バイトの値 (u32 / i32 / f32) の並び
 *
 *   u32 magic ("LNPE"), u32 version (1)
 *   u32 paramCount, f32[4] × paramCount                     公開パラメータの既定値
 *   u32 curveCount, { u32 domain, f32 t0, f32 t1, f32[64] } × curveCount
 *   u32 gradientCount, f32[64 × 4] × gradientCount
 *   u32 emitterCount, Emitter × emitterCount
 *
 *   Scalar = u32 kind, u32 source, f32 a, f32 b, i32 curveA, i32 curveB
 *   Color  = u32 kind, u32 source, f32[4] a, f32[4] b, i32 gradient
 *
 *   Emitter =
 *     u32 capacity, u32 simulationSpace
 *     u32 spawnMode, Scalar rate, f32 maxPerSecond
 *     u32 burstCount, { f32 time, Scalar count, Scalar interval, u32 cycles } × burstCount
 *     u32 shapeType, f32[3] offset, f32 radius, f32[3] size, u32 region, f32 band, f32 margin, f32 zMin, f32 zMax
 *     Scalar lifetime, Scalar size, Scalar rotation[3], Color color, Scalar velocity[3], Scalar angularVelocity[3]
 *     u32 forceCount, { u32 type, f32[3] a, f32[3] b, i32 paramSlot } × forceCount
 *     Scalar velocityOverLife[3]
 *     u32 sway, u32 axis, u32 wave, Scalar amplitude, Scalar period
 *     u32 limitSpeed, Scalar max, f32 dampen
 *     Scalar sizeOverLife, Scalar alphaOverLife, Color colorOverLife
 *     u32 killOutsideCamera, u32 edges, f32 margin
 *     u32 rendererCount, Renderer × rendererCount
 *
 *   Renderer =
 *     f32[2] pivot, u32 align, f32 speedScale, f32 lengthScale,
 *     u32 flipbook, u32 cols, u32 rows, u32 frameStart, u32 frameEnd, u32 mode, f32 cycles, f32 fps, u32 randomStart,
 *     u32 pixelSnap, u32 projection, f32 focalLength, u32 sortByDepth
 */
Result<Ref<ParticleEffectDesc>> ParticleEffectDesc::createFromBinary(const void* data, size_t size) {
    if (!data) return LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "data is null");

    BinaryReader r(data, size);
    if (r.u32() != kBinaryMagic) return LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Not a particle effect binary");
    if (r.u32() != kBinaryVersion) return LN_MAKE_ERROR_WITH_CODE(ErrorCode::NotSupported, "Unsupported particle effect version");

    auto desc = create();

    const uint32_t paramCount = r.count(kParticleParamSlots);
    for (uint32_t i = 0; i < paramCount; ++i) {
        Color c = r.color();
        desc->paramDefaults[i] = {c.r, c.g, c.b, c.a};
    }

    const uint32_t curveCount = r.count(4096);
    desc->curves.resize(curveCount);
    for (auto& c : desc->curves) {
        c.domain = r.enumValue<ParticleCurveDomain>(3);
        c.t0 = r.f32();
        c.t1 = r.f32();
        for (auto& v : c.values) {
            v = r.f32();
        }
        if (c.t1 < c.t0) {
            r.fail();
        }
        c.buildIntegral();
    }

    const uint32_t gradientCount = r.count(4096);
    desc->gradients.resize(gradientCount);
    for (auto& g : desc->gradients) {
        for (auto& c : g) {
            c = r.color();
        }
    }

    const uint32_t emitterCount = r.count(256);
    desc->emitters.resize(emitterCount);
    for (uint32_t e = 0; e < emitterCount && r.ok(); ++e) {
        auto& em = desc->emitters[e];
        em.capacity = r.count(kMaxEmitterCapacity);
        em.simulationSpace = r.enumValue<ParticleSimulationSpace>(2);

        em.spawnMode = r.enumValue<ParticleSpawnMode>(3);
        em.rate = readScalar(r, *desc.get());
        em.maxPerSecond = r.f32();
        em.bursts.resize(r.count(256));
        for (auto& b : em.bursts) {
            b.time = r.f32();
            b.count = readScalar(r, *desc.get());
            b.interval = readScalar(r, *desc.get());
            b.cycles = r.u32();
        }

        em.shapeType = r.enumValue<ParticleShapeType>(4);
        em.shapeOffset = r.vec3();
        em.shapeRadius = r.f32();
        em.shapeSize = r.vec3();
        em.region = r.enumValue<ParticleRegion>(5);
        em.band = r.f32();
        em.shapeMargin = r.f32();
        em.zRange.x = r.f32();
        em.zRange.y = r.f32();

        em.lifetime = readScalar(r, *desc.get());
        em.size = readScalar(r, *desc.get());
        for (auto& v : em.rotation) {
            v = readScalar(r, *desc.get());
        }
        em.color = readColor(r, *desc.get());
        for (auto& v : em.velocity) {
            v = readScalar(r, *desc.get());
        }
        for (auto& v : em.angularVelocity) {
            v = readScalar(r, *desc.get());
        }

        em.forces.resize(r.count(64));
        for (auto& f : em.forces) {
            f.type = r.enumValue<ParticleForceType>(2);
            f.a = r.vec3();
            f.b = r.vec3();
            f.paramSlot = r.i32();
            if (f.paramSlot < -1 || f.paramSlot >= kParticleParamSlots) {
                r.fail();
            }
        }
        for (auto& v : em.velocityOverLife) {
            v = readScalar(r, *desc.get());
        }

        em.sway = r.u32() != 0;
        em.swayAxis = r.enumValue<uint32_t>(3);
        em.swayWave = r.enumValue<ParticleWave>(2);
        em.swayAmplitude = readScalar(r, *desc.get());
        em.swayPeriod = readScalar(r, *desc.get());

        em.limitSpeed = r.u32() != 0;
        em.limitSpeedMax = readScalar(r, *desc.get());
        em.limitSpeedDampen = r.f32();

        em.sizeOverLife = readScalar(r, *desc.get());
        em.alphaOverLife = readScalar(r, *desc.get());
        em.colorOverLife = readColor(r, *desc.get());

        em.killOutsideCamera = r.u32() != 0;
        em.killEdges = r.u32() & 0xF;
        em.killMargin = r.f32();

        const uint32_t rendererCount = r.count(16);
        for (uint32_t i = 0; i < rendererCount && r.ok(); ++i) {
            ParticleRendererDesc rd;
            rd.emitterIndex = e;
            rd.pivot.x = r.f32();
            rd.pivot.y = r.f32();
            rd.align = r.enumValue<ParticleAlign>(2);
            rd.speedScale = r.f32();
            rd.lengthScale = r.f32();
            rd.flipbook = r.u32() != 0;
            rd.cols = r.u32();
            rd.rows = r.u32();
            rd.frameStart = r.u32();
            rd.frameEnd = r.u32();
            rd.flipbookMode = r.enumValue<ParticleFlipbookMode>(2);
            rd.cycles = r.f32();
            rd.fps = r.f32();
            rd.randomStart = r.u32() != 0;
            rd.pixelSnap = r.u32() != 0;
            rd.projection = r.enumValue<ParticleProjection>(2);
            rd.focalLength = r.f32();
            rd.sortByDepth = r.u32() != 0;
            if (rd.cols == 0 || rd.rows == 0 || rd.cols > 256 || rd.rows > 256) {
                r.fail();
            }
            if (rd.frameStart > rd.frameEnd || rd.frameEnd >= rd.cols * rd.rows) {
                r.fail();
            }
            if (rd.projection == ParticleProjection::Perspective && !(rd.focalLength > 0.0f)) {
                r.fail();
            }
            desc->renderers.push_back(rd);
        }
    }

    if (!r.ok() || !r.atEnd()) {
        return LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Malformed particle effect binary");
    }
    return desc;
}

//------------------------------------------------------------------------------
// ParticleWorld の内部状態
//------------------------------------------------------------------------------

/** エミッタごとの粒 (SoA, 消えた粒は末尾と入れ替えて詰める) */
struct ParticleWorld::EmitterState {
    uint32_t count = 0;
    std::vector<float> px, py, pz; // 位置
    std::vector<float> qx, qy, qz; // 直前のステップの位置 (描画時の補間に使う)
    std::vector<float> vx, vy, vz; // 速度
    std::vector<float> age;
    std::vector<float> life;       // 負なら無限
    std::vector<uint32_t> pid;

    uint32_t nextPid = 0;
    float time = 0.0f;
    float rateAccum = 0.0f;
    float fillAccum = 0.0f;
    bool emitting = true;
    uint32_t pendingEmit = 0;

    struct BurstState {
        float next = 0.0f;
        uint32_t cycle = 0;
    };
    std::vector<BurstState> bursts;

    void allocate(uint32_t capacity) {
        for (auto* v : {&px, &py, &pz, &qx, &qy, &qz, &vx, &vy, &vz, &age, &life}) {
            v->resize(capacity);
        }
        pid.resize(capacity);
    }

    void remove(uint32_t i) {
        const uint32_t last = count - 1;
        for (auto* v : {&px, &py, &pz, &qx, &qy, &qz, &vx, &vy, &vz, &age, &life}) {
            (*v)[i] = (*v)[last];
        }
        pid[i] = pid[last];
        --count;
    }

    Vector3 position(uint32_t i) const { return {px[i], py[i], pz[i]}; }
    Vector3 previous(uint32_t i) const { return {qx[i], qy[i], qz[i]}; }
};

struct ParticleWorld::Instance {
    uint32_t handle = 0;
    Ref<ParticleEffectDesc> desc;
    uint32_t seed = 0;
    std::vector<EmitterState> emitters;
    bool paused = false;
    bool stopping = false;
    bool placed = false;
    float timeScale = 1.0f;
    float capacityScale = 1.0f;
    float rateScale = 1.0f;
    Color tint = Color::white();
    std::array<Vector4, kParticleParamSlots> params{};
    Transform transform;
    Vector3 prevPosition;
    float accumulator = 0.0f;
    uint32_t stepIndex = 0;
    uint32_t reserved = 0;

    uint32_t totalCount() const {
        uint32_t n = 0;
        for (const auto& es : emitters) {
            n += es.count;
        }
        return n;
    }

    /** 放出を終えたかどうか (mode: none で、すべてのバーストが有限回で撃ち終わったときだけ true) */
    bool emissionFinished() const {
        for (size_t e = 0; e < emitters.size(); ++e) {
            const auto& d = desc->emitters[e];
            const auto& es = emitters[e];
            if (es.pendingEmit > 0) return false;
            if (d.spawnMode != ParticleSpawnMode::None || d.bursts.empty()) return false;
            for (size_t b = 0; b < d.bursts.size(); ++b) {
                if (d.bursts[b].cycles == 0 || es.bursts[b].cycle < d.bursts[b].cycles) return false;
            }
        }
        return true;
    }
};

//------------------------------------------------------------------------------
// ParticleWorld
//------------------------------------------------------------------------------

Result<Ref<ParticleWorld>> ParticleWorld::create(const LNParticleWorldSettings& settings) {
    if (settings.maxInstances == 0 || settings.maxInstances > 0xFFFF) {
        return LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "maxInstances must be 1 - 65535");
    }
    auto world = Ref<ParticleWorld>::adopt(new ParticleWorld());
    world->m_maxParticles = settings.maxParticles;
    world->m_stepDt = 1.0f / (settings.stepHz > 0.0f ? settings.stepHz : 60.0f);
    world->m_instances.resize(settings.maxInstances);
    world->m_states.resize(settings.maxInstances);
    world->m_sharedState.instanceCount = settings.maxInstances;
    world->m_sharedState.instances = world->m_states.data();
    world->m_descResolver = [](uint32_t handle) -> ParticleEffectDesc* {
        auto* core = CoreInstance::instance();
        if (!core) return nullptr;
        return dynamic_cast<ParticleEffectDesc*>(core->objectRegistry()->resolve(handle));
    };
    return world;
}

ParticleWorld::Instance* ParticleWorld::findInstance(uint32_t handle) {
    const uint32_t index = handle & 0xFFFF;
    if (index >= m_instances.size()) return nullptr;
    auto* inst = m_instances[index].get();
    return (inst && inst->handle == handle) ? inst : nullptr;
}

const ParticleWorld::Instance* ParticleWorld::findInstance(uint32_t handle) const {
    return const_cast<ParticleWorld*>(this)->findInstance(handle);
}

void ParticleWorld::destroyInstance(Instance& inst, uint32_t flags) {
    const uint32_t index = inst.handle & 0xFFFF;
    m_reservedParticles -= inst.reserved;
    m_states[index] = {inst.handle, 0, flags};
    m_instances[index].reset();
}

uint32_t ParticleWorld::particleCount(uint32_t instance) const {
    const auto* inst = findInstance(instance);
    return inst ? inst->totalCount() : 0;
}

float ParticleWorld::perspectiveFocal(const ParticleEffectDesc& desc, uint32_t emitterIndex) const {
    for (const auto& rd : desc.renderers) {
        if (rd.emitterIndex == emitterIndex && rd.projection == ParticleProjection::Perspective) {
            return rd.focalLength;
        }
    }
    return 0.0f;
}

Result<void> ParticleWorld::submit(const void* commands, size_t size) {
    if (!commands && size > 0) return LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "commands is null");

    const auto* bytes = static_cast<const uint8_t*>(commands);
    size_t pos = 0;
    Result<void> result;
    while (pos < size) {
        if (pos + 4 > size) {
            result = LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Truncated particle command header");
            break;
        }
        const uint32_t op = bytes[pos] | (bytes[pos + 1] << 8);
        const uint32_t len = bytes[pos + 2] | (bytes[pos + 3] << 8);
        pos += 4;
        if (pos + len > size) {
            result = LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Truncated particle command");
            break;
        }
        BinaryReader r(bytes + pos, len);
        pos += len;

        if (op == LN_PARTICLE_COMMAND_SET_CAMERA_RECT) {
            for (auto& v : m_camera) {
                v = r.f32();
            }
            if (!r.ok()) {
                result = LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Malformed particle command %u", op);
                break;
            }
            continue;
        }

        const uint32_t handle = r.u32();
        if (op == LN_PARTICLE_COMMAND_SPAWN) {
            const uint32_t descHandle = r.u32();
            const uint32_t seed = r.u32();
            const uint32_t index = handle & 0xFFFF;
            if (!r.ok() || index >= m_instances.size() || (handle >> 16) == 0) {
                result = LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Invalid particle instance handle");
                break;
            }
            if (m_instances[index]) {
                destroyInstance(*m_instances[index], LN_PARTICLE_INSTANCE_DESTROYED);
            }

            ParticleEffectDesc* desc = m_descResolver ? m_descResolver(descHandle) : nullptr;
            uint32_t need = 0;
            if (desc) {
                for (const auto& em : desc->emitters) {
                    need += em.capacity;
                }
            }
            if (!desc || m_reservedParticles + need > m_maxParticles) {
                m_states[index] = {handle, 0, LN_PARTICLE_INSTANCE_SPAWN_FAILED};
                continue;
            }

            auto inst = std::make_unique<Instance>();
            inst->handle = handle;
            inst->desc = Ref<ParticleEffectDesc>::retain(desc);
            inst->seed = seed;
            inst->params = desc->paramDefaults;
            inst->reserved = need;
            inst->emitters.resize(desc->emitters.size());
            for (size_t e = 0; e < desc->emitters.size(); ++e) {
                auto& es = inst->emitters[e];
                es.allocate(desc->emitters[e].capacity);
                es.bursts.resize(desc->emitters[e].bursts.size());
                for (size_t b = 0; b < es.bursts.size(); ++b) {
                    es.bursts[b].next = desc->emitters[e].bursts[b].time;
                }
            }
            m_reservedParticles += need;
            m_instances[index] = std::move(inst);
            continue;
        }

        Instance* inst = findInstance(handle);
        if (!inst) {
            // 破棄済みのインスタンスへのコマンドは無視する (クライアントは 1 フレーム遅れで破棄を知る)
            continue;
        }

        switch (op) {
            case LN_PARTICLE_COMMAND_DESTROY:
                destroyInstance(*inst, LN_PARTICLE_INSTANCE_DESTROYED);
                inst = nullptr;
                break;
            case LN_PARTICLE_COMMAND_SET_EMITTING: {
                const uint32_t mask = r.u32();
                const bool on = r.u32() != 0;
                for (size_t e = 0; e < inst->emitters.size() && e < 32; ++e) {
                    if (mask & (1u << e)) {
                        inst->emitters[e].emitting = on;
                    }
                }
                break;
            }
            case LN_PARTICLE_COMMAND_STOP: {
                const uint32_t mode = r.u32();
                inst->stopping = true;
                for (auto& es : inst->emitters) {
                    es.emitting = false;
                    es.pendingEmit = 0;
                    if (mode == LN_PARTICLE_STOP_MODE_CLEAR) {
                        es.count = 0;
                    }
                }
                break;
            }
            case LN_PARTICLE_COMMAND_SET_PAUSED: inst->paused = r.u32() != 0; break;
            case LN_PARTICLE_COMMAND_SET_TIME_SCALE: inst->timeScale = std::max(0.0f, r.f32()); break;
            case LN_PARTICLE_COMMAND_SET_CAPACITY_SCALE: inst->capacityScale = std::clamp(r.f32(), 0.0f, 1.0f); break;
            case LN_PARTICLE_COMMAND_SET_RATE_SCALE: inst->rateScale = std::max(0.0f, r.f32()); break;
            case LN_PARTICLE_COMMAND_SET_TINT: inst->tint = r.color(); break;
            case LN_PARTICLE_COMMAND_SET_PARAM: {
                const uint32_t slot = r.u32();
                const Color v = r.color();
                if (slot < kParticleParamSlots) {
                    inst->params[slot] = {v.r, v.g, v.b, v.a};
                }
                break;
            }
            case LN_PARTICLE_COMMAND_SET_TRANSFORM: {
                inst->transform.position = r.vec3();
                const Color q = r.color();
                inst->transform.rotation = Quaternion{q.r, q.g, q.b, q.a};
                inst->transform.scale = r.vec3();
                if (!inst->placed) {
                    inst->prevPosition = inst->transform.position;
                    inst->placed = true;
                }
                break;
            }
            case LN_PARTICLE_COMMAND_PREWARM: prewarm(*inst, r.f32()); break;
            case LN_PARTICLE_COMMAND_EMIT: {
                const uint32_t emitter = r.u32();
                const uint32_t count = r.u32();
                if (emitter < inst->emitters.size()) {
                    inst->emitters[emitter].pendingEmit += count;
                }
                break;
            }
            default:
                // 未知のコマンドは読み飛ばす (新しいクライアントと古いランタイムの組み合わせ)
                break;
        }
        if (!r.ok()) {
            result = LN_MAKE_ERROR_WITH_CODE(ErrorCode::InvalidArgument, "Malformed particle command %u", op);
            break;
        }
        if (inst && inst->stopping && inst->totalCount() == 0) {
            destroyInstance(*inst, LN_PARTICLE_INSTANCE_DESTROYED);
        }
    }
    refreshSharedState();
    return result;
}

void ParticleWorld::update(float elapsedSeconds) {
    if (!(elapsedSeconds > 0.0f)) {
        refreshSharedState();
        return;
    }
    for (auto& slot : m_instances) {
        if (!slot || slot->paused) continue;
        Instance& inst = *slot;
        inst.accumulator += elapsedSeconds * inst.timeScale;
        // 経過秒数がちょうどステップの倍数のとき、誤差で 1 ステップ減らないよう少しだけ切り上げる
        uint32_t steps = static_cast<uint32_t>(inst.accumulator / m_stepDt + 1e-3f);
        if (steps > kMaxStepsPerUpdate) {
            // 処理落ちで遅れた分は捨てる
            inst.accumulator -= static_cast<float>(steps - kMaxStepsPerUpdate) * m_stepDt;
            steps = kMaxStepsPerUpdate;
        }
        const Vector3 from = inst.prevPosition;
        const Vector3 to = inst.transform.position;
        for (uint32_t s = 0; s < steps; ++s) {
            stepInstance(inst,
                         m_stepDt,
                         lerp(from, to, static_cast<float>(s) / steps),
                         lerp(from, to, static_cast<float>(s + 1) / steps));
        }
        inst.accumulator = std::max(0.0f, inst.accumulator - static_cast<float>(steps) * m_stepDt);
        if (steps > 0) {
            inst.prevPosition = to;
        }

        if (inst.stopping && inst.totalCount() == 0) {
            destroyInstance(inst, LN_PARTICLE_INSTANCE_DESTROYED);
        }
    }
    refreshSharedState();
}

void ParticleWorld::refreshSharedState() {
    uint32_t total = 0;
    for (size_t i = 0; i < m_instances.size(); ++i) {
        const auto& inst = m_instances[i];
        if (!inst) continue;
        const uint32_t count = inst->totalCount();
        uint32_t flags = LN_PARTICLE_INSTANCE_ALIVE;
        if (count == 0 && inst->emissionFinished()) {
            flags |= LN_PARTICLE_INSTANCE_FINISHED;
        }
        m_states[i] = {inst->handle, count, flags};
        total += count;
    }
    m_sharedState.particleCount = total;
}

void ParticleWorld::prewarm(Instance& inst, float seconds) {
    if (!(seconds > 0.0f)) return;
    // 描画しないので、粗いステップでまとめて進める
    const uint32_t steps = std::max(1u, static_cast<uint32_t>(std::ceil(seconds * kPrewarmHz)));
    const float dt = seconds / static_cast<float>(steps);
    const Vector3 pos = inst.transform.position;
    for (uint32_t s = 0; s < steps; ++s) {
        stepInstance(inst, dt, pos, pos);
    }
    for (auto& es : inst.emitters) {
        std::copy_n(es.px.begin(), es.count, es.qx.begin());
        std::copy_n(es.py.begin(), es.count, es.qy.begin());
        std::copy_n(es.pz.begin(), es.count, es.qz.begin());
    }
    inst.prevPosition = pos;
}

void ParticleWorld::stepInstance(Instance& inst, float dt, const Vector3& emitterFrom, const Vector3& emitterTo) {
    for (uint32_t e = 0; e < inst.emitters.size(); ++e) {
        stepEmitter(inst, e, dt, emitterFrom, emitterTo);
    }
    ++inst.stepIndex;
}

void ParticleWorld::stepEmitter(Instance& inst, uint32_t e, float dt, const Vector3& emitterFrom, const Vector3& emitterTo) {
    const ParticleEffectDesc& desc = *inst.desc.get();
    const ParticleEmitterDesc& d = desc.emitters[e];
    EmitterState& es = inst.emitters[e];

    const uint32_t effectiveCap =
        std::min(d.capacity, static_cast<uint32_t>(std::floor(static_cast<float>(d.capacity) * inst.capacityScale)));
    const ParticleRandom stepRandom{inst.seed ^ pcg(inst.stepIndex), e, 0};

    // 1. 放出数
    uint32_t spawnCount = es.pendingEmit;
    es.pendingEmit = 0;
    if (es.emitting) {
        if (d.spawnMode == ParticleSpawnMode::Rate) {
            CurveTimes times;
            times.emitterTime = es.time;
            const float rate = std::max(0.0f, evalScalar(desc, d.rate, times, stepRandom(kStreamRate), 0.0f));
            es.rateAccum += rate * inst.rateScale * dt;
            const auto n = static_cast<uint32_t>(es.rateAccum);
            es.rateAccum -= static_cast<float>(n);
            spawnCount += n;
        } else if (d.spawnMode == ParticleSpawnMode::Fill) {
            uint32_t n = effectiveCap > es.count ? effectiveCap - es.count : 0;
            if (d.maxPerSecond > 0.0f) {
                es.fillAccum = std::min(es.fillAccum + d.maxPerSecond * dt, std::max(1.0f, d.maxPerSecond));
                n = std::min(n, static_cast<uint32_t>(es.fillAccum));
                es.fillAccum -= static_cast<float>(n);
            }
            spawnCount += n;
        }
        for (size_t b = 0; b < d.bursts.size(); ++b) {
            const auto& burst = d.bursts[b];
            auto& bs = es.bursts[b];
            for (uint32_t guard = 0; guard < kMaxBurstsPerStep; ++guard) {
                if (bs.next > es.time + dt) break;
                if (burst.cycles != 0 && bs.cycle >= burst.cycles) break;
                const ParticleRandom br{inst.seed, e, bs.cycle};
                const CurveTimes times{0.0f, 0.0f, es.time};
                const float count = evalScalar(desc, burst.count, times, br(kStreamBurstCount + b), 0.0f);
                spawnCount += static_cast<uint32_t>(std::max(0.0f, std::round(count)));
                ++bs.cycle;
                const float interval = evalScalar(desc, burst.interval, times, br(kStreamBurstInterval + b), 1.0f);
                bs.next += std::max(interval, 1e-3f);
            }
        }
    }
    spawnCount = std::min(spawnCount, effectiveCap > es.count ? effectiveCap - es.count : 0);

    // 直前の位置を覚える (描画時の補間用)
    std::copy_n(es.px.begin(), es.count, es.qx.begin());
    std::copy_n(es.py.begin(), es.count, es.qy.begin());
    std::copy_n(es.pz.begin(), es.count, es.qz.begin());

    // 2. 新しい粒の位置と初期値
    const float focal = d.shapeType == ParticleShapeType::CameraRect ? perspectiveFocal(desc, e) : 0.0f;
    const Matrix4x4 rotation = Matrix4x4::fromQuaternion(inst.transform.rotation);
    for (uint32_t k = 0; k < spawnCount; ++k) {
        // 同じ位置に固まらないよう、生まれた時刻をステップの中で均等にずらす
        const float birth = dt * (static_cast<float>(k) + 0.5f) / static_cast<float>(spawnCount);
        const Vector3 emitterPos = lerp(emitterFrom, emitterTo, birth / dt);
        const uint32_t i = es.count++;
        const uint32_t pid = es.nextPid++;
        const ParticleRandom rnd{inst.seed, e, pid};
        const CurveTimes times{0.0f, 0.0f, es.time};

        Vector3 pos;
        Vector3 vel{
            evalScalar(desc, d.velocity[0], times, rnd.pick(d.velocity[0].source, kStreamVelX), 0.0f),
            evalScalar(desc, d.velocity[1], times, rnd.pick(d.velocity[1].source, kStreamVelY), 0.0f),
            evalScalar(desc, d.velocity[2], times, rnd.pick(d.velocity[2].source, kStreamVelZ), 0.0f),
        };
        if (d.shapeType == ParticleShapeType::CameraRect) {
            // カメラ矩形はワールド座標
            // perspective なら、その z で画面に見える範囲に出す
            const float z = lerp(d.zRange.x, d.zRange.y, rnd(kStreamShape2));
            const float k = focal > 0.0f ? std::max(0.0f, (focal - z) / focal) : 1.0f;
            const float m = d.shapeMargin;
            float left = m_camera[0] - m;
            float right = m_camera[0] + m_camera[2] + m;
            float bottom = m_camera[1] - m;
            float top = m_camera[1] + m_camera[3] + m;
            const float w = right - left;
            const float h = top - bottom;
            switch (d.region) {
                case ParticleRegion::PlusX: left = right - d.band * w; break;
                case ParticleRegion::MinusX: right = left + d.band * w; break;
                case ParticleRegion::PlusY: bottom = top - d.band * h; break;
                case ParticleRegion::MinusY: top = bottom + d.band * h; break;
                default: break;
            }
            const float cx = m_camera[0] + m_camera[2] * 0.5f;
            const float cy = m_camera[1] + m_camera[3] * 0.5f;
            pos = {cx + (lerp(left, right, rnd(kStreamShape0)) - cx) * k,
                   cy + (lerp(bottom, top, rnd(kStreamShape1)) - cy) * k,
                   z};
            if (d.simulationSpace == ParticleSimulationSpace::Local) {
                // ponytail: ローカル空間への変換は平行移動だけ (回転、拡大したエミッタでカメラ矩形を使うなら逆行列にする)
                pos = pos - emitterPos;
            }
        } else {
            Vector3 local;
            switch (d.shapeType) {
                case ParticleShapeType::Circle: {
                    const float a = rnd(kStreamShape0) * 2.0f * kPi;
                    const float r = d.shapeRadius * std::sqrt(rnd(kStreamShape1));
                    local = {std::cos(a) * r, std::sin(a) * r, 0.0f};
                    break;
                }
                case ParticleShapeType::Box:
                    local = {(rnd(kStreamShape0) - 0.5f) * d.shapeSize.x,
                             (rnd(kStreamShape1) - 0.5f) * d.shapeSize.y,
                             (rnd(kStreamShape2) - 0.5f) * d.shapeSize.z};
                    break;
                default: break;
            }
            local = local + d.shapeOffset;
            if (d.simulationSpace == ParticleSimulationSpace::World) {
                const auto& s = inst.transform.scale;
                pos = emitterPos + rotation.transformCoord({local.x * s.x, local.y * s.y, local.z * s.z});
                vel = rotation.transformCoord(vel);
            } else {
                pos = local;
            }
        }

        float life = -1.0f;
        if (d.lifetime.enabled()) {
            life = std::max(0.0f, evalScalar(desc, d.lifetime, times, rnd.pick(d.lifetime.source, kStreamLifetime), 0.0f));
        }

        es.px[i] = es.qx[i] = pos.x;
        es.py[i] = es.qy[i] = pos.y;
        es.pz[i] = es.qz[i] = pos.z;
        es.vx[i] = vel.x;
        es.vy[i] = vel.y;
        es.vz[i] = vel.z;
        // 生まれた時刻からステップの終わりまで進めるため、ステップの開始時点の年齢を負にしておく
        es.age[i] = -birth;
        es.life[i] = life;
        es.pid[i] = pid;
    }

    // 3 - 5. 力、速さの上限、積分、寿命
    const bool worldSpace = d.simulationSpace == ParticleSimulationSpace::World;
    const float killFocal = d.killOutsideCamera ? perspectiveFocal(desc, e) : 0.0f;
    const float camCx = m_camera[0] + m_camera[2] * 0.5f;
    const float camCy = m_camera[1] + m_camera[3] * 0.5f;
    for (uint32_t i = es.count; i-- > 0;) {
        const ParticleRandom rnd{inst.seed, e, es.pid[i]};
        const float a0 = std::max(0.0f, es.age[i]);
        const float a1 = es.age[i] + dt;
        const float pdt = a1 - a0;
        Vector3 v{es.vx[i], es.vy[i], es.vz[i]};

        for (size_t f = 0; f < d.forces.size(); ++f) {
            const auto& force = d.forces[f];
            Vector3 accel = force.a;
            if (force.type == ParticleForceType::Random) {
                const ParticleRandom sr{inst.seed ^ pcg(inst.stepIndex), e, es.pid[i]};
                const uint32_t s = kStreamForce + static_cast<uint32_t>(f) * 4;
                accel = {lerp(force.a.x, force.b.x, sr(s)), lerp(force.a.y, force.b.y, sr(s + 1)),
                         lerp(force.a.z, force.b.z, sr(s + 2))};
            } else if (force.paramSlot >= 0) {
                const auto& p = inst.params[force.paramSlot];
                accel = accel + Vector3{p.x, p.y, p.z};
            }
            v = v + accel * pdt;
        }

        if (d.limitSpeed) {
            const CurveTimes times{0.0f, a0, es.time};
            const float maxSpeed =
                evalScalar(desc, d.limitSpeedMax, times, rnd.pick(d.limitSpeedMax.source, kStreamLimitSpeed), 0.0f);
            const float speed = v.length();
            if (speed > maxSpeed && speed > 0.0f) {
                const float limited = maxSpeed + (speed - maxSpeed) * (1.0f - std::clamp(d.limitSpeedDampen, 0.0f, 1.0f));
                v = v * (limited / speed);
            }
        }

        // semi-implicit Euler
        // velocityOverLife と sway は速度に積まず、このステップの変位にだけ足す
        Vector3 disp = v * pdt;
        const float life = es.life[i];
        for (int c = 0; c < 3; ++c) {
            const auto& vol = d.velocityOverLife[c];
            if (!vol.enabled()) continue;
            const float r = rnd.pick(vol.source, kStreamVolX + c);
            const float dv = displacement(desc, vol, a0, a1, life, es.time, r);
            if (c == 0) {
                disp.x += dv;
            }
            else if (c == 1) {
                disp.y += dv;
            }
            else {
                disp.z += dv;
            }
        }
        if (d.sway) {
            const CurveTimes times{0.0f, a0, es.time};
            const float amp = evalScalar(desc, d.swayAmplitude, times, rnd.pick(d.swayAmplitude.source, kStreamSwayAmplitude), 0.0f);
            const float period = std::max(
                1e-4f, evalScalar(desc, d.swayPeriod, times, rnd.pick(d.swayPeriod.source, kStreamSwayPeriod), 1.0f));
            const float phase = rnd(kStreamSwayPhase);
            const float dv = amp * (wave(d.swayWave, a1 / period + phase) - wave(d.swayWave, a0 / period + phase));
            if (d.swayAxis == 0) {
                disp.x += dv;
            }
            else if (d.swayAxis == 1) {
                disp.y += dv;
            }
            else {
                disp.z += dv;
            }
        }

        es.vx[i] = v.x;
        es.vy[i] = v.y;
        es.vz[i] = v.z;
        es.px[i] += disp.x;
        es.py[i] += disp.y;
        es.pz[i] += disp.z;
        es.age[i] = a1;

        bool dead = life >= 0.0f && a1 >= life;
        if (!dead && d.killOutsideCamera) {
            Vector3 wp = es.position(i);
            if (!worldSpace) {
                wp = wp + inst.transform.position;
            }
            float x = wp.x;
            float y = wp.y;
            if (killFocal > 0.0f) {
                const float denom = killFocal - wp.z;
                if (denom <= 0.0f) {
                    dead = true;
                } else {
                    const float k = killFocal / denom;
                    x = camCx + (x - camCx) * k;
                    y = camCy + (y - camCy) * k;
                }
            }
            const float m = d.killMargin;
            if ((d.killEdges & kParticleEdgePlusX) && x > m_camera[0] + m_camera[2] + m) {
                dead = true;
            }
            if ((d.killEdges & kParticleEdgeMinusX) && x < m_camera[0] - m) {
                dead = true;
            }
            if ((d.killEdges & kParticleEdgePlusY) && y > m_camera[1] + m_camera[3] + m) {
                dead = true;
            }
            if ((d.killEdges & kParticleEdgeMinusY) && y < m_camera[1] - m) {
                dead = true;
            }
        }
        if (dead) {
            es.remove(i);
        }
    }
    es.time += dt;
}

uint32_t ParticleWorld::stateHash(uint32_t instance) const {
    const auto* inst = findInstance(instance);
    if (!inst) return 0;
    // FNV-1a
    uint32_t h = 2166136261u;
    auto mix = [&h](uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            h ^= (v >> (i * 8)) & 0xFF;
            h *= 16777619u;
        }
    };
    auto quantize = [](float v) { return static_cast<uint32_t>(static_cast<int32_t>(std::lround(v * 1024.0f))); };
    for (const auto& es : inst->emitters) {
        mix(es.count);
        for (uint32_t i = 0; i < es.count; ++i) {
            mix(es.pid[i]);
            mix(quantize(es.px[i]));
            mix(quantize(es.py[i]));
            mix(quantize(es.pz[i]));
            mix(quantize(es.age[i]));
        }
    }
    return h;
}

uint32_t ParticleWorld::quadCount(uint32_t instance, uint32_t rendererIndex) const {
    const auto* inst = findInstance(instance);
    if (!inst || rendererIndex >= inst->desc->renderers.size()) return 0;
    return inst->emitters[inst->desc->renderers[rendererIndex].emitterIndex].count;
}

uint32_t ParticleWorld::writeQuads(uint32_t instance, uint32_t rendererIndex, const Matrix4x4& transform,
                                   Vertex* out, uint32_t maxQuads) {
    auto* inst = findInstance(instance);
    if (!inst || rendererIndex >= inst->desc->renderers.size()) return 0;
    const ParticleEffectDesc& desc = *inst->desc.get();
    const ParticleRendererDesc& rd = desc.renderers[rendererIndex];
    const uint32_t e = rd.emitterIndex;
    const ParticleEmitterDesc& d = desc.emitters[e];
    const EmitterState& es = inst->emitters[e];

    const float alpha = std::clamp(inst->accumulator / m_stepDt, 0.0f, 1.0f);
    const bool local = d.simulationSpace == ParticleSimulationSpace::Local;
    const Matrix4x4 world = local ? transform * inst->transform.matrix() : transform;
    const Vector3 normal = BatchProcessor::spriteNormal(world);

    const float frameW = rd.textureSize.x / static_cast<float>(rd.flipbook ? rd.cols : 1);
    const float frameH = rd.textureSize.y / static_cast<float>(rd.flipbook ? rd.rows : 1);
    const float focal = rd.projection == ParticleProjection::Perspective ? rd.focalLength : 0.0f;
    Vector2 center{m_camera[0] + m_camera[2] * 0.5f, m_camera[1] + m_camera[3] * 0.5f};
    if (local) {
        center = center - Vector2{inst->transform.position.x, inst->transform.position.y};
    }

    // 奥 (z が小さい) から手前の順に描く
    std::vector<uint32_t> order(es.count);
    std::iota(order.begin(), order.end(), 0u);
    if (focal > 0.0f && rd.sortByDepth) {
        std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
            return lerp(es.qz[a], es.pz[a], alpha) < lerp(es.qz[b], es.pz[b], alpha);
        });
    }

    const uint32_t frameCount = rd.frameEnd - rd.frameStart + 1;
    uint32_t written = 0;
    for (uint32_t i : order) {
        if (written >= maxQuads) break;
        const ParticleRandom rnd{inst->seed, e, es.pid[i]};
        Vector3 p = lerp(es.previous(i), es.position(i), alpha);
        const float age = std::max(0.0f, es.age[i] - (1.0f - alpha) * m_stepDt);
        const float life = es.life[i];
        const CurveTimes times{life > 0.0f ? std::clamp(age / life, 0.0f, 1.0f) : 0.0f, age, es.time};

        float size = evalScalar(desc, d.size, times, rnd.pick(d.size.source, kStreamSize), 1.0f);
        if (d.sizeOverLife.enabled()) {
            size *= evalScalar(desc, d.sizeOverLife, times, rnd(kStreamSizeOverLife), 1.0f);
        }
        Color color = evalColor(desc, d.color, times.life, rnd.pick(d.color.source, kStreamColor));
        if (d.colorOverLife.enabled()) {
            color = mul(color, evalColor(desc, d.colorOverLife, times.life, 0.0f));
        }
        color = mul(color, inst->tint);
        if (d.alphaOverLife.enabled()) {
            color.a *= evalScalar(desc, d.alphaOverLife, times, rnd(kStreamAlphaOverLife), 1.0f);
        }

        // 回転 (度, X, Y, Z)
        float angles[3];
        for (int a = 0; a < 3; ++a) {
            angles[a] = evalScalar(desc, d.rotation[a], times, rnd.pick(d.rotation[a].source, kRotationStreams[a]), 0.0f) +
                        evalScalar(desc, d.angularVelocity[a], times, rnd.pick(d.angularVelocity[a].source, kAngularVelocityStreams[a]), 0.0f) * age;
        }
        float& angle = angles[2];
        float w = frameW * size;
        float h = frameH * size;
        if (rd.align == ParticleAlign::Velocity) {
            // 画像の下向きを進行方向に合わせる
            Vector3 dir = es.position(i) - es.previous(i);
            float speed = dir.length() / m_stepDt;
            if (!(dir.length() > 1e-6f)) {
                dir = {es.vx[i], es.vy[i], es.vz[i]};
                speed = dir.length();
            }
            if (dir.length() > 1e-6f) {
                angle = std::atan2(dir.y, dir.x) / kDegToRad + 90.0f;
            }
            h = h * rd.lengthScale + speed * rd.speedScale;
        }

        float u0 = 0.0f, v0 = 0.0f, us = 1.0f, vs = 1.0f;
        if (rd.flipbook) {
            uint32_t f = 0;
            if (rd.flipbookMode == ParticleFlipbookMode::Fps) {
                f = static_cast<uint32_t>(std::max(0.0f, age * rd.fps));
            } else {
                f = static_cast<uint32_t>(std::max(0.0f, times.life * rd.cycles * static_cast<float>(frameCount)));
                // 寿命の最後の瞬間に 1 周目の先頭へ戻らないようにする
                if (rd.cycles <= 1.0f) {
                    f = std::min(f, frameCount - 1);
                }
            }
            if (rd.randomStart) {
                f += static_cast<uint32_t>(rnd(kStreamFlipbook) * static_cast<float>(frameCount));
            }
            const uint32_t index = rd.frameStart + f % frameCount;
            us = 1.0f / static_cast<float>(rd.cols);
            vs = 1.0f / static_cast<float>(rd.rows);
            u0 = static_cast<float>(index % rd.cols) * us;
            v0 = static_cast<float>(index / rd.cols) * vs;
        }

        // 四隅 (Y-Up, pivot (0, 0) が見た目の左上)
        const float left = -rd.pivot.x * w;
        const float right = (1.0f - rd.pivot.x) * w;
        const float top = rd.pivot.y * h;
        const float bottom = -(1.0f - rd.pivot.y) * h;
        const float cx[4] = {left, right, left, right};
        const float cy[4] = {top, top, bottom, bottom};
        const float uu[4] = {u0, u0 + us, u0, u0 + us};
        const float vv[4] = {v0, v0, v0 + vs, v0 + vs};

        // 板の X 軸と Y 軸 (Z, X, Y の順に回す)
        const float sinX = std::sin(angles[0] * kDegToRad), cosX = std::cos(angles[0] * kDegToRad);
        const float sinY = std::sin(angles[1] * kDegToRad), cosY = std::cos(angles[1] * kDegToRad);
        const float sinZ = std::sin(angle * kDegToRad), cosZ = std::cos(angle * kDegToRad);
        const Vector3 axisU{cosZ * cosY + sinZ * sinX * sinY, sinZ * cosX, -cosZ * sinY + sinZ * sinX * cosY};
        const Vector3 axisV{-sinZ * cosY + cosZ * sinX * sinY, cosZ * cosX, sinZ * sinY + cosZ * sinX * cosY};

        Vector3 corners[4];
        for (int j = 0; j < 4; ++j) {
            corners[j] = p + axisU * cx[j] + axisV * cy[j];
        }

        // 投影
        Vector2 snap;
        if (focal > 0.0f) {
            if (focal - p.z <= 0.0f) continue;
            bool behind = false;
            for (auto& c : corners) {
                const float denom = focal - c.z;
                if (denom <= 0.0f) {
                    behind = true;
                    break;
                }
                const float k = focal / denom;
                c.x = center.x + (c.x - center.x) * k;
                c.y = center.y + (c.y - center.y) * k;
            }
            if (behind) continue;
            const float k = focal / (focal - p.z);
            p.x = center.x + (p.x - center.x) * k;
            p.y = center.y + (p.y - center.y) * k;
        }
        if (rd.pixelSnap) {
            snap = {std::round(p.x) - p.x, std::round(p.y) - p.y};
        }

        // X か Y で傾いた板は法線も回す
        Vector3 n = normal;
        if (angles[0] != 0.0f || angles[1] != 0.0f) {
            const Vector3 axisN{cosX * sinY, -sinX, cosX * cosY};
            const Matrix4x4 r(axisU.x, axisU.y, axisU.z, 0, axisV.x, axisV.y, axisV.z, 0, axisN.x, axisN.y, axisN.z, 0, 0, 0, 0, 1);
            n = BatchProcessor::spriteNormal(world * r);
        }

        Vertex* v = out + written * 4;
        for (int j = 0; j < 4; ++j) {
            Vertex vert{};
            vert.position = world.transformCoord({corners[j].x + snap.x, corners[j].y + snap.y, corners[j].z});
            vert.normal = n;
            vert.uv = {uu[j], vv[j]};
            vert.color = color;
            vert.tangent = {1, 0, 0, 1};
            v[j] = vert;
        }
        ++written;
    }
    return written;
}

} // namespace ln
