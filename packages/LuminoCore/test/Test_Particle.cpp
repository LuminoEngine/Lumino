#include <LuminoCore/Graphics/Particle.hpp>
#include <LuminoCore/Graphics/Batch.hpp>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace ln;

namespace {

//------------------------------------------------------------------------------
// ヘルパー
//------------------------------------------------------------------------------

uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

/** LNParticleCommand のコマンドバッファを組み立てます。 */
struct Commands {
    std::vector<uint8_t> bytes;

    Commands& op(uint16_t code, std::initializer_list<uint32_t> words) {
        const uint16_t len = static_cast<uint16_t>(words.size() * 4);
        bytes.push_back(code & 0xFF);
        bytes.push_back(code >> 8);
        bytes.push_back(len & 0xFF);
        bytes.push_back(len >> 8);
        for (uint32_t w : words) {
            for (int i = 0; i < 4; ++i) {
                bytes.push_back((w >> (i * 8)) & 0xFF);
            }
        }
        return *this;
    }
    Commands& spawn(uint32_t inst, uint32_t seed) { return op(LN_PARTICLE_COMMAND_SPAWN, {inst, 1, seed}); }
    Commands& camera(float x, float y, float w, float h) {
        return op(LN_PARTICLE_COMMAND_SET_CAMERA_RECT, {bits(x), bits(y), bits(w), bits(h)});
    }
    Commands& f32(uint16_t code, uint32_t inst, float v) { return op(code, {inst, bits(v)}); }
};

constexpr uint32_t kInst = (1u << 16) | 0; // 世代 1、インデックス 0

/** 粒の数が一定に保たれやすい、寿命のある単純なエミッタを返します。 */
ParticleEmitterDesc simpleEmitter() {
    ParticleEmitterDesc e;
    e.capacity = 100;
    e.spawnMode = ParticleSpawnMode::Rate;
    e.rate = ParticleScalar::constant(60);
    e.lifetime = ParticleScalar::range(0.5f, 1.0f);
    e.velocity[0] = ParticleScalar::range(-50, 50);
    e.velocity[1] = ParticleScalar::range(100, 200);
    e.shapeType = ParticleShapeType::Circle;
    e.shapeRadius = 10;
    return e;
}

Ref<ParticleEffectDesc> makeDesc(const ParticleEmitterDesc& emitter) {
    auto desc = ParticleEffectDesc::create();
    desc->emitters.push_back(emitter);
    ParticleRendererDesc rd;
    rd.emitterIndex = 0;
    desc->renderers.push_back(rd);
    return desc;
}

Ref<ParticleWorld> makeWorld(ParticleEffectDesc* desc, uint32_t maxParticles = 10000) {
    LNParticleWorldSettings s{maxParticles, 16, 60.0f};
    auto world = *ParticleWorld::create(s);
    world->setDescResolver([desc](uint32_t handle) { return handle == 1 ? desc : nullptr; });
    return world;
}

void run(ParticleWorld* world, float seconds, float dt = 1.0f / 60.0f) {
    for (float t = 0; t < seconds - 1e-6f; t += dt) {
        world->update(dt);
    }
}

const LNParticleInstanceState& stateOf(ParticleWorld* world, uint32_t inst) {
    return world->sharedState().instances[inst & 0xFFFF];
}

} // namespace

//------------------------------------------------------------------------------
// カーブ
//------------------------------------------------------------------------------

TEST(Test_ParticleCurve, EvaluateClampsOutsideKeys) {
    auto c = ParticleCurve::fromKeys({{0, 0}, {0.18f, 1}}, ParticleCurveDomain::Age);
    EXPECT_NEAR(c.evaluate(-1.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(c.evaluate(0.09f), 0.5f, 1e-3f);
    EXPECT_NEAR(c.evaluate(5.0f), 1.0f, 1e-6f);
}

TEST(Test_ParticleCurve, IntegralMatchesFineNumericIntegration) {
    // 揺り返しのような折れ線 (0 -> 100 -> -50 -> 0)
    auto c = ParticleCurve::fromKeys({{0, 0}, {0.3f, 100}, {0.7f, -50}, {1.0f, 0}}, ParticleCurveDomain::Life);
    for (float t : {0.1f, 0.35f, 0.5f, 0.9f, 1.0f, 1.5f}) {
        double sum = 0.0;
        const int n = 100000;
        for (int i = 0; i < n; ++i) {
            const float x = t * (static_cast<float>(i) + 0.5f) / n;
            sum += c.evaluate(x) * (t / n);
        }
        EXPECT_NEAR(c.integrate(t), sum, 1e-2) << "t=" << t;
    }
}

//------------------------------------------------------------------------------
// 決定論
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, SameSeedGivesSameState) {
    auto desc = makeDesc(simpleEmitter());
    auto hashAfter = [&](uint32_t seed) {
        auto world = makeWorld(desc.get());
        Commands cmd;
        cmd.spawn(kInst, seed);
        EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
        run(world.get(), 2.0f);
        EXPECT_GT(world->particleCount(kInst), 0u);
        return world->stateHash(kInst);
    };
    EXPECT_EQ(hashAfter(42), hashAfter(42));
    EXPECT_NE(hashAfter(42), hashAfter(43));
}

TEST(Test_ParticleWorld, UpdateIsIndependentOfFrameSplit) {
    // 固定ステップなので、経過秒数の刻み方が違っても同じステップ数なら同じ結果になる
    auto desc = makeDesc(simpleEmitter());
    auto hashWith = [&](float dt) {
        auto world = makeWorld(desc.get());
        Commands cmd;
        cmd.spawn(kInst, 7);
        EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
        run(world.get(), 1.0f, dt);
        return world->stateHash(kInst);
    };
    EXPECT_EQ(hashWith(1.0f / 60.0f), hashWith(1.0f / 30.0f));
}

//------------------------------------------------------------------------------
// 上限と停止
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, FillKeepsEffectiveCapacity) {
    auto e = simpleEmitter();
    e.spawnMode = ParticleSpawnMode::Fill;
    e.lifetime = ParticleScalar::constant(0.5f);
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).f32(LN_PARTICLE_COMMAND_SET_CAPACITY_SCALE, kInst, 0.6f);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    // 放出はステップの先頭、寿命切れはステップの最後なので、寿命で消えたステップだけ一時的に減る
    uint32_t full = 0;
    for (int i = 0; i < 120; ++i) {
        world->update(1.0f / 60.0f);
        const uint32_t n = world->particleCount(kInst);
        EXPECT_LE(n, 60u);
        if (n == 60u) {
            ++full;
        }
    }
    EXPECT_GE(full, 110u);
}

TEST(Test_ParticleWorld, LoweringCapacityKeepsExistingParticles) {
    auto e = simpleEmitter();
    e.spawnMode = ParticleSpawnMode::Fill;
    e.lifetime = ParticleScalar::constant(1.0f);
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    ASSERT_EQ(world->particleCount(kInst), 100u);

    Commands lower;
    lower.f32(LN_PARTICLE_COMMAND_SET_CAPACITY_SCALE, kInst, 0.2f);
    EXPECT_TRUE(world->submit(lower.bytes.data(), lower.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    EXPECT_EQ(world->particleCount(kInst), 100u);

    // 寿命で減ったあとは、新しい上限まで戻るだけ
    run(world.get(), 1.5f);
    EXPECT_EQ(world->particleCount(kInst), 20u);
}

TEST(Test_ParticleWorld, StopEmittingKeepsParticlesThenDestroys) {
    auto desc = makeDesc(simpleEmitter());
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    run(world.get(), 0.5f);
    const uint32_t before = world->particleCount(kInst);
    ASSERT_GT(before, 0u);

    Commands stop;
    stop.op(LN_PARTICLE_COMMAND_STOP, {kInst, LN_PARTICLE_STOP_MODE_EMITTING});
    EXPECT_TRUE(world->submit(stop.bytes.data(), stop.bytes.size()).has_value());
    EXPECT_EQ(world->particleCount(kInst), before);
    EXPECT_TRUE(stateOf(world.get(), kInst).flags & LN_PARTICLE_INSTANCE_ALIVE);

    run(world.get(), 1.1f); // 寿命は最大 1 秒
    EXPECT_EQ(stateOf(world.get(), kInst).flags, static_cast<uint32_t>(LN_PARTICLE_INSTANCE_DESTROYED));
    EXPECT_EQ(world->sharedState().particleCount, 0u);
}

TEST(Test_ParticleWorld, StopAndClearDestroysImmediately) {
    auto desc = makeDesc(simpleEmitter());
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    run(world.get(), 0.5f);

    Commands stop;
    stop.op(LN_PARTICLE_COMMAND_STOP, {kInst, LN_PARTICLE_STOP_MODE_CLEAR});
    EXPECT_TRUE(world->submit(stop.bytes.data(), stop.bytes.size()).has_value());
    EXPECT_EQ(stateOf(world.get(), kInst).flags, static_cast<uint32_t>(LN_PARTICLE_INSTANCE_DESTROYED));
    EXPECT_EQ(world->particleCount(kInst), 0u);
}

TEST(Test_ParticleWorld, SpawnFailsWhenPoolIsShort) {
    auto desc = makeDesc(simpleEmitter()); // capacity 100
    auto world = makeWorld(desc.get(), 150);
    Commands cmd;
    cmd.spawn(kInst, 1).spawn((1u << 16) | 1, 2);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    EXPECT_TRUE(stateOf(world.get(), kInst).flags & LN_PARTICLE_INSTANCE_ALIVE);
    EXPECT_EQ(stateOf(world.get(), 1).flags, static_cast<uint32_t>(LN_PARTICLE_INSTANCE_SPAWN_FAILED));
}

TEST(Test_ParticleWorld, CommandsToStaleHandleAreIgnored) {
    auto desc = makeDesc(simpleEmitter());
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).op(LN_PARTICLE_COMMAND_DESTROY, {kInst});
    // 世代の違うハンドルへのコマンドは無視される
    cmd.spawn((2u << 16) | 0, 1).op(LN_PARTICLE_COMMAND_DESTROY, {kInst});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    EXPECT_TRUE(stateOf(world.get(), 0).flags & LN_PARTICLE_INSTANCE_ALIVE);
    EXPECT_EQ(stateOf(world.get(), 0).instance, (2u << 16) | 0);
}

TEST(Test_ParticleWorld, MalformedCommandFails) {
    auto desc = makeDesc(simpleEmitter());
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1);
    cmd.bytes.resize(cmd.bytes.size() - 2);
    EXPECT_FALSE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
}

//------------------------------------------------------------------------------
// 放出
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, BurstIntervalStaysInRange) {
    ParticleEmitterDesc e;
    e.capacity = 10;
    e.lifetime = ParticleScalar::constant(0.05f);
    ParticleBurst b;
    b.time = 0.0f;
    b.count = ParticleScalar::constant(1);
    b.interval = ParticleScalar::range(1.7f, 4.0f);
    b.cycles = 0;
    e.bursts.push_back(b);
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 9);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());

    std::vector<float> times;
    const float dt = 1.0f / 60.0f;
    uint32_t prev = 0;
    for (int i = 0; i < 60 * 60; ++i) {
        world->update(dt);
        const uint32_t n = world->particleCount(kInst);
        if (n > prev) {
            times.push_back(static_cast<float>(i) * dt);
        }
        prev = n;
    }
    ASSERT_GE(times.size(), 10u);
    bool varied = false;
    for (size_t i = 1; i < times.size(); ++i) {
        const float interval = times[i] - times[i - 1];
        EXPECT_GE(interval, 1.7f - 2 * dt);
        EXPECT_LE(interval, 4.0f + 2 * dt);
        if (std::abs(interval - (times[1] - times[0])) > 0.1f) {
            varied = true;
        }
    }
    // 間隔は毎回引き直す
    EXPECT_TRUE(varied);
}

TEST(Test_ParticleWorld, EmitCommandSpawnsWithoutEmission) {
    ParticleEmitterDesc e;
    e.capacity = 50;
    e.lifetime = ParticleScalar::constant(10.0f);
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 12});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    EXPECT_EQ(world->particleCount(kInst), 12u);
    // mode: none でバーストが無いエミッタは Emit 用なので、終わったとはみなさない
    run(world.get(), 0.5f);
    EXPECT_FALSE(stateOf(world.get(), kInst).flags & LN_PARTICLE_INSTANCE_FINISHED);
}

TEST(Test_ParticleWorld, FiniteBurstReportsFinished) {
    ParticleEmitterDesc e;
    e.capacity = 10;
    e.lifetime = ParticleScalar::constant(0.2f);
    ParticleBurst b;
    b.count = ParticleScalar::constant(5);
    b.cycles = 1;
    e.bursts.push_back(b);
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    EXPECT_EQ(world->particleCount(kInst), 5u);
    EXPECT_FALSE(stateOf(world.get(), kInst).flags & LN_PARTICLE_INSTANCE_FINISHED);
    run(world.get(), 0.5f);
    EXPECT_EQ(stateOf(world.get(), kInst).flags,
              static_cast<uint32_t>(LN_PARTICLE_INSTANCE_ALIVE | LN_PARTICLE_INSTANCE_FINISHED));
}

//------------------------------------------------------------------------------
// kill.outsideCamera
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, OutsideCameraKillsOnlyAtSelectedEdges) {
    // 画面の中央から上下に飛ばし、下の辺でだけ消す
    ParticleEmitterDesc e;
    e.capacity = 2;
    e.velocity[1] = ParticleScalar::constant(0);
    e.killOutsideCamera = true;
    e.killEdges = kParticleEdgeMinusY;
    e.killMargin = 10.0f;
    auto desc = makeDesc(e);
    auto world = makeWorld(desc.get());

    Commands cmd;
    cmd.camera(0, 0, 100, 100).spawn(kInst, 1);
    cmd.op(LN_PARTICLE_COMMAND_SET_TRANSFORM, {kInst, bits(50), bits(50), 0, 0, 0, 0, bits(1), bits(1), bits(1), bits(1)});
    cmd.op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 1});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    ASSERT_EQ(world->particleCount(kInst), 1u);

    // 重力の向きを変えて、上へ飛ぶ粒は残り、下へ飛ぶ粒は消えること
    auto up = e;
    up.forces.push_back({ParticleForceType::Constant, {0, 1000, 0}, {}, -1});
    auto down = e;
    down.forces.push_back({ParticleForceType::Constant, {0, -1000, 0}, {}, -1});
    for (auto* variant : {&up, &down}) {
        auto d = makeDesc(*variant);
        auto w = makeWorld(d.get());
        EXPECT_TRUE(w->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
        run(w.get(), 2.0f);
        EXPECT_EQ(w->particleCount(kInst), variant == &up ? 1u : 0u);
    }
}

//------------------------------------------------------------------------------
// prewarm
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, PrewarmIsDeterministicAndReachesSteadyState) {
    auto e = simpleEmitter();
    e.rate = ParticleScalar::constant(60);
    e.lifetime = ParticleScalar::constant(1.0f);
    auto desc = makeDesc(e);
    auto prewarmed = [&]() {
        auto world = makeWorld(desc.get());
        Commands cmd;
        cmd.spawn(kInst, 5).f32(LN_PARTICLE_COMMAND_PREWARM, kInst, 3.0f);
        EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
        return world;
    };
    auto a = prewarmed();
    auto b = prewarmed();
    EXPECT_EQ(a->stateHash(kInst), b->stateHash(kInst));
    // rate 60 * 寿命 1 秒 = 定常で約 60 粒
    EXPECT_NEAR(static_cast<float>(a->particleCount(kInst)), 60.0f, 6.0f);
}

//------------------------------------------------------------------------------
// 頂点
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, WriteQuadsUsesTextureFrameSizeAndTransform) {
    ParticleEmitterDesc e;
    e.capacity = 1;
    e.size = ParticleScalar::constant(2.0f);
    e.color.kind = ParticleColorValue::Kind::Constant;
    e.color.a = Color{1, 0.5f, 0.25f, 1};
    auto desc = makeDesc(e);
    desc->renderers[0].textureSize = {32, 16};
    desc->renderers[0].flipbook = true;
    desc->renderers[0].cols = 2;
    desc->renderers[0].rows = 1;
    desc->renderers[0].frameEnd = 1;
    desc->renderers[0].flipbookMode = ParticleFlipbookMode::Fps;
    desc->renderers[0].fps = 0.0f;
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).op(LN_PARTICLE_COMMAND_SET_TINT, {kInst, bits(1), bits(1), bits(1), bits(0.5f)});
    cmd.op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 1});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);

    ASSERT_EQ(world->quadCount(kInst, 0), 1u);
    Vertex v[4];
    // Y-Down の 2D 用に y と z を反転する行列 + 平行移動
    const Matrix4x4 m = Matrix4x4::translate({100, 200, 0}) * Matrix4x4::scale({1, -1, -1});
    ASSERT_EQ(world->writeQuads(kInst, 0, m, v, 4), 1u);
    // コマは 16 x 16、大きさ 2 倍で 32 x 32、pivot は中央
    EXPECT_NEAR(v[0].position.x, 84.0f, 1e-3f);  // 左上
    EXPECT_NEAR(v[0].position.y, 184.0f, 1e-3f); // Y-Up の上は Y-Down の上 (小さい y)
    EXPECT_NEAR(v[3].position.x, 116.0f, 1e-3f); // 右下
    EXPECT_NEAR(v[3].position.y, 216.0f, 1e-3f);
    EXPECT_NEAR(v[1].uv.x, 0.5f, 1e-6f);         // 1 コマ目の右端
    EXPECT_NEAR(v[0].color.g, 0.5f, 1e-6f);
    EXPECT_NEAR(v[0].color.a, 0.5f, 1e-6f);      // tint
}

TEST(Test_ParticleWorld, WriteQuadsAlignsToVelocity) {
    ParticleEmitterDesc e;
    e.capacity = 1;
    e.velocity[0] = ParticleScalar::constant(100);
    auto desc = makeDesc(e);
    desc->renderers[0].textureSize = {4, 10};
    desc->renderers[0].align = ParticleAlign::Velocity;
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 1});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);
    world->update(1.0f / 60.0f);

    Vertex v[4];
    ASSERT_EQ(world->writeQuads(kInst, 0, Matrix4x4::identity(), v, 4), 1u);
    // +x に進む粒は、画像の下向きが +x を向く
    const float width = std::abs(v[3].position.x - v[0].position.x);
    const float height = std::abs(v[3].position.y - v[0].position.y);
    EXPECT_NEAR(width, 10.0f, 1e-3f);
    EXPECT_NEAR(height, 4.0f, 1e-3f);
}

TEST(Test_ParticleWorld, WriteQuadsTiltsAroundX) {
    ParticleEmitterDesc e;
    e.capacity = 1;
    e.rotation[0] = ParticleScalar::constant(60);
    auto desc = makeDesc(e);
    desc->renderers[0].textureSize = {4, 10};
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.spawn(kInst, 1).op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 1});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);

    Vertex v[4];
    ASSERT_EQ(world->writeQuads(kInst, 0, Matrix4x4::identity(), v, 4), 1u);
    // X 軸まわりに 60 度倒すと、高さは cos60 倍になり、上端は手前 (+z) に出る
    const float s = std::sin(60.0f * 3.14159265f / 180.0f);
    EXPECT_NEAR(v[0].position.x, -2.0f, 1e-3f);
    EXPECT_NEAR(v[0].position.y, 2.5f, 1e-3f);
    EXPECT_NEAR(v[0].position.z, 5.0f * s, 1e-3f);
    EXPECT_NEAR(v[3].position.y, -2.5f, 1e-3f);
    EXPECT_NEAR(v[3].position.z, -5.0f * s, 1e-3f);
    // 法線も一緒に倒れる
    EXPECT_NEAR(v[0].normal.x, 0.0f, 1e-4f);
    EXPECT_NEAR(v[0].normal.y, -s, 1e-4f);
    EXPECT_NEAR(v[0].normal.z, 0.5f, 1e-4f);
}

TEST(Test_ParticleWorld, WriteQuadsProjectsTiltedCornersInPerspective) {
    ParticleEmitterDesc e;
    e.capacity = 1;
    e.rotation[1] = ParticleScalar::constant(60);
    auto desc = makeDesc(e);
    desc->renderers[0].textureSize = {10, 10};
    desc->renderers[0].projection = ParticleProjection::Perspective;
    desc->renderers[0].focalLength = 100.0f;
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.camera(-50, -50, 100, 100).spawn(kInst, 1).op(LN_PARTICLE_COMMAND_EMIT, {kInst, 0, 1});
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    world->update(1.0f / 60.0f);

    Vertex v[4];
    ASSERT_EQ(world->writeQuads(kInst, 0, Matrix4x4::identity(), v, 4), 1u);
    // Y 軸まわりに倒すと、手前 (+z) に出た左辺は奥の右辺より長く見える
    const float leftHeight = v[0].position.y - v[2].position.y;
    const float rightHeight = v[1].position.y - v[3].position.y;
    EXPECT_GT(v[0].position.z, v[1].position.z);
    EXPECT_GT(leftHeight, rightHeight);
}

//------------------------------------------------------------------------------
// バッチ
//------------------------------------------------------------------------------

TEST(Test_ParticleWorld, DrawCommandSortsWithSprites) {
    DrawCommandBuffer buf;
    auto* mat = reinterpret_cast<Material*>(0x1000);
    buf.drawSprite(mat, 0, Matrix4x4::identity(), {}, {1, 1}, {}, {}, {1, 1}, Color::white());
    buf.drawParticles(mat, 0, nullptr, kInst, 0, Matrix4x4::identity());
    buf.drawSprite(mat, 0, Matrix4x4::identity(), {}, {1, 1}, {}, {}, {1, 1}, Color::white());
    auto& cmds = buf.commands();
    BatchProcessor::sortCommands(cmds);
    // 同じ zIndex なら投入順のまま (スプライトとパーティクルを同じグループで描く)
    EXPECT_EQ(cmds[0].type, DrawCommandType::Sprite);
    EXPECT_EQ(cmds[1].type, DrawCommandType::Particles);
    EXPECT_EQ(cmds[2].type, DrawCommandType::Sprite);
}

//------------------------------------------------------------------------------
// バイナリ
//------------------------------------------------------------------------------

TEST(Test_ParticleEffectDesc, RejectsMalformedBinary) {
    const uint8_t garbage[] = {1, 2, 3, 4, 5, 6, 7, 8};
    EXPECT_FALSE(ParticleEffectDesc::createFromBinary(garbage, sizeof(garbage)).has_value());
}

TEST(Test_ParticleEffectDesc, LoadsFixtureFromLuminojs) {
    // luminojs の compileParticleEffect が test/assets/particle-sample.json から作ったもの
    // luminojs 側のテストが、compile の結果がこのファイルと一致することを確かめている
    std::ifstream file(LN_TEST_ASSETS_DIR "/particle-sample.lnpe", std::ios::binary);
    ASSERT_TRUE(file.is_open());
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    auto result = ParticleEffectDesc::createFromBinary(data.data(), data.size());
    ASSERT_TRUE(result.has_value()) << result.error().message;
    auto& desc = *result;
    ASSERT_EQ(desc->emitters.size(), 2u);
    EXPECT_EQ(desc->emitters[0].capacity, 90u);
    EXPECT_EQ(desc->emitters[0].spawnMode, ParticleSpawnMode::Fill);
    EXPECT_EQ(desc->emitters[0].shapeType, ParticleShapeType::CameraRect);
    EXPECT_EQ(desc->emitters[0].killEdges, static_cast<uint32_t>(kParticleEdgeMinusY));
    EXPECT_EQ(desc->renderers.size(), 2u);
    EXPECT_EQ(desc->renderers[1].emitterIndex, 1u);
    // スカラーの rotation は Z 軸、{ x, z } の angularVelocity は軸ごと
    EXPECT_EQ(desc->emitters[1].rotation[0].kind, ParticleScalar::Kind::None);
    EXPECT_EQ(desc->emitters[1].rotation[2].kind, ParticleScalar::Kind::Range);
    EXPECT_EQ(desc->emitters[1].angularVelocity[0].kind, ParticleScalar::Kind::Range);
    EXPECT_EQ(desc->emitters[1].angularVelocity[1].kind, ParticleScalar::Kind::None);
    EXPECT_EQ(desc->emitters[1].angularVelocity[2].a, 30.0f);

    // 同じシードで動かした状態のハッシュは、WASM の luminojs でも同じ値になる
    // luminojs の smoke テスト (PARTICLE_SAMPLE_NATIVE_HASH) が同じ手順で比べている
    // 手順か結果が変わったら両方を更新すること
    auto world = makeWorld(desc.get());
    Commands cmd;
    cmd.camera(0, -720, 1280, 720).spawn(kInst, 42);
    EXPECT_TRUE(world->submit(cmd.bytes.data(), cmd.bytes.size()).has_value());
    for (int i = 0; i < 120; ++i) {
        world->update(1.0f / 60.0f);
    }
    EXPECT_GT(world->particleCount(kInst), 0u);
    EXPECT_EQ(world->stateHash(kInst), 0xbb31d46au);
}
