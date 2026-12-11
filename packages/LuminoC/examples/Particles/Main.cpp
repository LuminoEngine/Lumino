/**
 * いくつかのパーティクルサンプルを切り替えながら描画します。
 */
#include "ParticleHelpers.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace particle_sample;

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 720;
constexpr float kSceneSeconds = 10.0f;

//------------------------------------------------------------------------------
// パーティクル設定
// 座標は画面中央が原点で Y-Up
// 速度は px/秒、寿命は秒
// size はテクスチャの倍率 (光の粒は 32 x 32、雨筋は 4 x 32)
// カーブとグラデーションのキーは寿命の割合 (0 - 1) の昇順に並べる
//------------------------------------------------------------------------------

EffectPreset MakeFire() {
    // 焚火: 奥から煙、炎、火の粉の順に重ねる
    EmitterPreset smoke;
    smoke.capacity = 160;
    smoke.rate = 30;
    smoke.radius = 24;
    smoke.offsetY = 45;
    smoke.lifetime = {2.0f, 3.5f};
    smoke.size = {1.5f, 2.5f};
    smoke.velocityX = {-15, 15};
    smoke.velocityY = {55, 95};
    smoke.swayAmplitude = {10, 25};
    smoke.sizeOverLife = {{0, 0.5f}, {1, 3.0f}};
    smoke.colorOverLife = {
        {0, {0.18f, 0.16f, 0.19f, 0}},
        {0.2f, {0.24f, 0.22f, 0.26f, 0.3f}},
        {1, {0.12f, 0.13f, 0.16f, 0}}};
    smoke.blend = LN_BLEND_MODE_ALPHA;

    EmitterPreset flame;
    flame.capacity = 300;
    flame.rate = 160;
    flame.shape = Shape::Box;
    flame.width = 70;
    flame.height = 12;
    flame.lifetime = {0.65f, 1.25f};
    flame.size = {1.5f, 2.8f};
    flame.velocityX = {-22, 22};
    flame.velocityY = {95, 170};
    flame.accelY = 35;
    flame.swayAmplitude = {6, 16};
    flame.swayPeriod = {0.4f, 0.9f};
    flame.sizeOverLife = {{0, 0.6f}, {0.15f, 1.0f}, {1, 0}};
    flame.colorOverLife = {
        {0, {1.0f, 0.85f, 0.35f, 0}},
        {0.12f, {1.0f, 0.65f, 0.12f, 0.7f}},
        {0.55f, {1.0f, 0.18f, 0.02f, 0.6f}},
        {1, {0.4f, 0.02f, 0.0f, 0}}};

    EmitterPreset sparks;
    sparks.capacity = 100;
    sparks.rate = 20;
    sparks.radius = 30;
    sparks.lifetime = {1.2f, 2.8f};
    sparks.size = {0.08f, 0.18f};
    sparks.velocityX = {-35, 35};
    sparks.velocityY = {110, 210};
    sparks.accelY = -25;
    sparks.swayAmplitude = {8, 20};
    sparks.colorOverLife = {{0, {1, 0.8f, 0.3f, 1}}, {1, {1, 0.1f, 0, 0}}};
    return {"fire", 3.0f, 0, -230, {smoke, flame, sparks}};
}

EffectPreset MakeExplosion() {
    // 爆発: 3 秒ごとに煙、火球、火花を一斉に放出する
    EmitterPreset smoke;
    smoke.capacity = 160;
    smoke.burstCount = 70;
    smoke.radius = 18;
    smoke.lifetime = {1.2f, 2.6f};
    smoke.size = {1.5f, 3.0f};
    smoke.velocityX = {-140, 140};
    smoke.velocityY = {-80, 140};
    smoke.accelY = 25;
    smoke.sizeOverLife = {{0, 0.4f}, {1, 2.8f}};
    smoke.colorOverLife = {
        {0, {0.4f, 0.24f, 0.12f, 0}},
        {0.15f, {0.25f, 0.22f, 0.24f, 0.5f}},
        {1, {0.1f, 0.12f, 0.15f, 0}}};
    smoke.blend = LN_BLEND_MODE_ALPHA;

    EmitterPreset fireball;
    fireball.capacity = 180;
    fireball.burstCount = 160;
    fireball.radius = 12;
    fireball.lifetime = {0.3f, 0.85f};
    fireball.size = {1.5f, 3.5f};
    fireball.velocityX = {-230, 230};
    fireball.velocityY = {-200, 230};
    fireball.sizeOverLife = {{0, 0.25f}, {0.15f, 1.3f}, {1, 0}};
    fireball.colorOverLife = {
        {0, {1, 1, 0.8f, 1}}, {0.25f, {1, 0.55f, 0.08f, 0.8f}}, {1, {0.8f, 0.04f, 0, 0}}};

    EmitterPreset sparks;
    sparks.capacity = 160;
    sparks.burstCount = 140;
    sparks.radius = 8;
    sparks.lifetime = {0.6f, 1.6f};
    sparks.size = {0.08f, 0.2f};
    sparks.velocityX = {-420, 420};
    sparks.velocityY = {-300, 420};
    sparks.accelY = -260;
    sparks.alignVelocity = true;
    sparks.speedScale = 0.025f;
    sparks.colorOverLife = {{0, {1, 0.95f, 0.6f, 1}}, {1, {1, 0.2f, 0.01f, 0}}};
    return {"explosion", 0, 0, -30, {smoke, fireball, sparks}};
}

EffectPreset MakeFantasy() {
    // 幻想的な粒子: 広い範囲でゆっくり上昇し、横に揺れながら淡く明滅する
    EmitterPreset motes;
    motes.capacity = 500;
    motes.rate = 65;
    motes.shape = Shape::Box;
    motes.width = 1100;
    motes.height = 520;
    motes.lifetime = {4, 7};
    motes.size = {0.15f, 0.5f};
    motes.velocityX = {-8, 8};
    motes.velocityY = {5, 18};
    motes.swayAmplitude = {12, 45};
    motes.swayPeriod = {2.5f, 5.5f};
    motes.sizeOverLife = {{0, 0}, {0.2f, 1}, {0.5f, 0.45f}, {0.75f, 1}, {1, 0}};
    motes.colorOverLife = {
        {0, {0.2f, 0.9f, 1, 0}},
        {0.25f, {0.3f, 1, 0.85f, 0.8f}},
        {0.65f, {0.55f, 0.4f, 1, 0.65f}},
        {1, {1, 0.4f, 0.85f, 0}}};
    return {"fantasy", 6, 0, -40, {motes}};
}

EffectPreset MakeRain() {
    // 雨: カメラ矩形全域に補充し、画面外へ落ちた粒を取り除く
    EmitterPreset drops;
    drops.capacity = 1400;
    drops.rate = 1000;
    drops.shape = Shape::CameraRect;
    drops.lifetime = {1.5f, 2};
    drops.size = {0.3f, 0.6f};
    drops.velocityX = {-140, -90};
    drops.velocityY = {-1000, -750};
    drops.accelY = -100;
    drops.sizeOverLife = {{0, 1}, {1, 1}};
    drops.colorOverLife = {
        {0, {0.5f, 0.65f, 0.9f, 0}},
        {0.06f, {0.5f, 0.65f, 0.9f, 0.55f}},
        {1, {0.5f, 0.65f, 0.9f, 0.55f}}};
    drops.texture = Texture::Streak;
    drops.blend = LN_BLEND_MODE_ALPHA;
    drops.alignVelocity = true;
    drops.speedScale = 0.025f;
    drops.killOutsideCamera = true;
    return {"rain", 2, 0, 0, {drops}};
}

EffectPreset MakeSnow() {
    // 雪: 正射影でも奥行きが伝わるよう、大きさと速度を奥、中間、手前で変える
    // カメラ矩形の上辺から放出し、奥から手前の順に重ねて描く
    EmitterPreset distant;
    distant.capacity = 1200;
    distant.rate = 22;
    distant.shape = Shape::CameraRect;
    distant.cameraBand = 0;
    distant.lifetime = {44, 50};
    distant.size = {0.07f, 0.14f};
    distant.velocityX = {-3, 3};
    distant.velocityY = {-32, -20};
    distant.swayAmplitude = {2, 6};
    distant.swayPeriod = {5, 9};
    distant.sizeOverLife = {{0, 1}, {1, 1}};
    distant.colorOverLife = {
        {0, {0.74f, 0.84f, 0.96f, 0}},
        {0.03f, {0.74f, 0.84f, 0.96f, 0.5f}},
        {1, {0.74f, 0.84f, 0.96f, 0.5f}}};
    distant.blend = LN_BLEND_MODE_ALPHA;
    distant.killOutsideCamera = true;

    // 中間の層
    EmitterPreset middle = distant;
    middle.capacity = 650;
    middle.rate = 30;
    middle.lifetime = {16, 20};
    middle.size = {0.20f, 0.38f};
    middle.velocityX = {-8, 8};
    middle.velocityY = {-85, -60};
    middle.swayAmplitude = {6, 16};
    middle.swayPeriod = {3.5f, 6.5f};
    middle.colorOverLife = {
        {0, {0.86f, 0.92f, 1, 0}}, {0.03f, {0.86f, 0.92f, 1, 0.8f}}, {1, {0.86f, 0.92f, 1, 0.8f}}};

    // 手前は数を控え、大きく速い雪にする
    EmitterPreset nearby = distant;
    nearby.capacity = 240;
    nearby.rate = 24;
    nearby.lifetime = {6, 8};
    nearby.size = {0.70f, 1.15f};
    nearby.velocityX = {-22, 22};
    nearby.velocityY = {-240, -160};
    nearby.swayAmplitude = {16, 36};
    nearby.swayPeriod = {2.5f, 4.5f};
    nearby.colorOverLife = {
        {0, {0.98f, 0.99f, 1, 0}}, {0.03f, {0.98f, 0.99f, 1, 0.9f}}, {1, {0.98f, 0.99f, 1, 0.9f}}};

    // 表示直後から画面全体に雪がある状態にする
    return {"snow", 42, 0, 0, {distant, middle, nearby}};
}

EffectPreset MakePetals() {
    // 舞い落ちる花弁: 3 軸で回し、真横を向いた瞬間に細くなって裏返るようにする
    EmitterPreset petals;
    petals.capacity = 400;
    petals.rate = 30;
    petals.shape = Shape::CameraRect;
    petals.zRange = {-900, 300};
    petals.lifetime = {16, 20};
    petals.size = {0.4f, 0.7f};
    petals.velocityX = {20, 60};
    petals.velocityY = {-110, -60};
    petals.swayAmplitude = {20, 50};
    // 初期姿勢をランダムにし、軸ごとの角速度を変えると、見かけの回転軸が粒ごとに揺らぐ
    petals.rotation[0] = {0, 360};
    petals.rotation[1] = {0, 360};
    petals.rotation[2] = {0, 360};
    petals.angularVelocity[0] = {90, 360};
    petals.angularVelocity[1] = {30, 180};
    petals.angularVelocity[2] = {-180, 180};
    petals.sizeOverLife = {{0, 1}, {1, 1}};
    petals.colorOverLife = {{0, {1, 1, 1, 0}}, {0.03f, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}};
    petals.texture = Texture::Petal;
    petals.blend = LN_BLEND_MODE_ALPHA;
    petals.focalLength = 600;
    petals.killOutsideCamera = true;
    return {"petals", 20, 0, 0, {petals}};
}

//------------------------------------------------------------------------------
// C API による定義の読み込み、コマンド送信、更新、描画
//------------------------------------------------------------------------------

/** 先に初期化し、すべてのハンドルを解放した後で終了します。 */
struct InstanceScope {
    InstanceScope() {
        LNInstanceInitializeSettings settings = {};
        settings.preferredBackend = LN_GRAPHICS_BACKEND_VULKAN;
        settings.enableValidation = LN_TRUE;
        Check(LNInstance_Initialize(&settings), "LNInstance_Initialize");
    }
    ~InstanceScope() { LNInstance_Terminate(); }
};

/** ウィンドウが閉じられるか指定フレーム数に達したら true を返します。 */
bool RunScene(
    const EffectPreset& effect,
    LNHandle window,
    LNHandle context,
    LNHandle camera,
    const std::array<LNHandle, 3>& textures,
    bool cycle,
    int& framesRemaining) {
    Handle desc, world;
    std::vector<Handle> materials(effect.emitters.size());

    // ローカル変数は逆順で破棄されるため、マテリアルより先に GPU の完了を待つ
    GpuIdleScope gpuIdle{context};
    const auto binary = CompileEffect(effect);
    Check(
        LNParticleEffectDesc_CreateFromBinary(
            binary.data(), static_cast<uint32_t>(binary.size()), &desc.value),
        "LNParticleEffectDesc_CreateFromBinary");

    uint32_t capacity = 0;
    for (uint32_t i = 0; i < effect.emitters.size(); ++i) {
        const auto& e = effect.emitters[i];
        capacity += e.capacity;
        int textureWidth, textureHeight;
        GetTextureSize(e.texture, textureWidth, textureHeight);
        Check(
            LNParticleEffectDesc_SetTextureSize(
                desc.value, i, static_cast<float>(textureWidth), static_cast<float>(textureHeight)),
            "LNParticleEffectDesc_SetTextureSize");
        Check(
            LNMaterial_CreateFromBuiltinShader(
                context, LN_BUILTIN_SHADER_UNLIT, &materials[i].value),
            "LNMaterial_CreateFromBuiltinShader");

        const LNHandle material = materials[i].value;
        Check(
            LNMaterial_SetMainTexture(material, textures[static_cast<size_t>(e.texture)]),
            "LNMaterial_SetMainTexture");
        Check(LNMaterial_SetBlendMode(material, e.blend), "LNMaterial_SetBlendMode");
        Check(LNMaterial_SetCullMode(material, LN_CULL_MODE_NONE), "LNMaterial_SetCullMode");
        Check(LNMaterial_SetDepthTestEnabled(material, LN_FALSE), "LNMaterial_SetDepthTestEnabled");
        Check(
            LNMaterial_SetDepthWriteEnabled(material, LN_FALSE), "LNMaterial_SetDepthWriteEnabled");
        Check(
            LNMaterial_SetSamplerState(
                material, LN_TEXTURE_FILTER_MODE_LINEAR, LN_TEXTURE_ADDRESS_MODE_CLAMP_TO_EDGE),
            "LNMaterial_SetSamplerState");
    }

    const LNParticleWorldSettings settings = {capacity, 1, 60.0f};
    Check(LNParticleWorld_Create(&settings, &world.value), "LNParticleWorld_Create");

    // 下位 16bit はスロット 0、上位 16bit は世代 1 (LNHandle とは別の識別子)
    constexpr uint32_t instance = 0x00010000;
    BinaryWriter commands;
    commands.command(LN_PARTICLE_COMMAND_SET_CAMERA_RECT, 16);
    commands.f32(-kWindowWidth * 0.5f);
    commands.f32(-kWindowHeight * 0.5f);
    commands.f32(static_cast<float>(kWindowWidth));
    commands.f32(static_cast<float>(kWindowHeight));
    commands.command(LN_PARTICLE_COMMAND_SPAWN, 12);
    commands.u32(instance);
    commands.u32(desc.value);
    commands.u32(1234);
    commands.command(LN_PARTICLE_COMMAND_SET_TRANSFORM, 44);
    commands.u32(instance);
    commands.vec3(effect.x, effect.y);
    commands.vec3(0, 0);
    commands.f32(1);
    commands.vec3(1, 1, 1);
    commands.command(LN_PARTICLE_COMMAND_PREWARM, 8);
    commands.u32(instance);
    commands.f32(effect.prewarm);
    commands.submit(world.value);

    const LNParticleWorldSharedState* state = nullptr;
    Check(LNParticleWorld_GetSharedState(world.value, &state), "LNParticleWorld_GetSharedState");
    if ((state->instances[0].flags & LN_PARTICLE_INSTANCE_ALIVE) == 0) {
        throw std::runtime_error("Particle instance failed to spawn");
    }
    printf("Effect: %s\n", effect.name);
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    float elapsed = 0;
    while (framesRemaining != 0 && (!cycle || elapsed < kSceneSeconds)) {
        LNBool quit = LN_FALSE;
        Check(LNWindow_ProcessEvents(window, &quit), "LNWindow_ProcessEvents");
        if (quit) {
            return true;
        }
        const auto now = Clock::now();
        const float dt = std::min(
            std::chrono::duration<float>(now - previous).count(), 1.0f / 15.0f);
        previous = now;
        elapsed += dt;
        Check(LNParticleWorld_Update(world.value, dt), "LNParticleWorld_Update");

        LNHandle renderer, colorBuffer, depthBuffer;
        const LNResult begin = LNGraphicsContext_BeginFrame(
            context, kWindowWidth, kWindowHeight, &renderer, &colorBuffer, &depthBuffer);
        if (begin == LN_ERROR_DEVICE_LOST) {
            continue;
        }
        Check(begin, "LNGraphicsContext_BeginFrame");
        LNRenderPassDesc pass;
        LNRenderPassDesc_Init(&pass);
        pass.colorAttachments[0].clearColor[0] = 0.018f;
        pass.colorAttachments[0].clearColor[1] = 0.025f;
        pass.colorAttachments[0].clearColor[2] = 0.045f;
        pass.colorAttachments[0].clearColor[3] = 1;
        Check(
            LNRenderer_BeginRenderPass(renderer, context, &pass, camera),
            "LNRenderer_BeginRenderPass");
        for (uint32_t i = 0; i < effect.emitters.size(); ++i) {
            // Y-Up の正射影カメラなので、空間を変換せずに描画できる
            Check(
                LNRenderer_DrawParticles(
                    renderer,
                    materials[i].value,
                    world.value,
                    instance,
                    i,
                    static_cast<int32_t>(i),
                    nullptr),
                "LNRenderer_DrawParticles");
        }
        Check(LNRenderer_EndRenderPass(renderer), "LNRenderer_EndRenderPass");
        const std::string label = std::string("Particles: ") + effect.name + " | " +
            std::to_string(state->particleCount) + " particles" +
            (cycle ? " | auto cycle: 10s" : "");
        Check(LNDebug_Print(context, label.c_str()), "LNDebug_Print");
        Check(LNGraphicsContext_EndFrame(context), "LNGraphicsContext_EndFrame");
        if (framesRemaining > 0) {
            --framesRemaining;
        }
    }
    return framesRemaining == 0;
}

int main(int argc, char** argv) {
    // 必要に応じて、コマンドラインから設定を読み込む
    const std::array<EffectPreset, 6> presets = {
        MakeFire(), MakeExplosion(), MakeFantasy(), MakeRain(), MakeSnow(), MakePetals()};
    int selected = -1;
    int framesRemaining = -1;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long count = std::strtol(argv[++i], &end, 10);
            if (*end == '\0' && count > 0 && count <= INT32_MAX) {
                framesRemaining = static_cast<int>(count);
                continue;
            }
        }
        else {
            for (int p = 0; p < static_cast<int>(presets.size()); ++p) {
                if (std::strcmp(argv[i], presets[p].name) == 0) {
                    selected = p;
                    break;
                }
            }
            if (selected >= 0 && std::strcmp(argv[i], presets[selected].name) == 0) {
                continue;
            }
        }
        fprintf(
            stderr, "Usage: LuminoC-Particles [fire|explosion|fantasy|rain|snow|petals] [--frames N]\n");
        return 1;
    }

    try {
        InstanceScope instanceScope;
        Handle window, camera, dot, streak, petal;
        Check(
            LNWindow_Create("LuminoC - Particles", kWindowWidth, kWindowHeight, &window.value),
            "LNWindow_Create");
        LNHandle context;
        Check(LNWindow_GetGraphicsContext(window.value, &context), "LNWindow_GetGraphicsContext");
        Check(LNCamera_Create(&camera.value), "LNCamera_Create");
        Check(
            LNCamera_SetOrthographic(
                camera.value,
                static_cast<float>(kWindowWidth),
                static_cast<float>(kWindowHeight),
                -1000,
                1000),
            "LNCamera_SetOrthographic");
        Check(LNCamera_SetLookAt(camera.value, 0, 0, 1, 0, 0, 0, 0, 1, 0), "LNCamera_SetLookAt");
        CreateTexture(context, Texture::Dot, dot);
        CreateTexture(context, Texture::Streak, streak);
        CreateTexture(context, Texture::Petal, petal);
        
        // Texture の列挙の順
        const std::array<LNHandle, 3> textures = {dot.value, streak.value, petal.value};
        printf(
            "LuminoC Particles: fire / explosion / fantasy / rain / snow / petals. Close the window to quit.\n");
        int current = selected >= 0 ? selected : 0;

        // メインループ
        while (!RunScene(
            presets[current],
            window.value,
            context,
            camera.value,
            textures,
            selected < 0,
            framesRemaining)) {
            current = (current + 1) % static_cast<int>(presets.size());
        }
    }
    catch (const std::exception& error) {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
