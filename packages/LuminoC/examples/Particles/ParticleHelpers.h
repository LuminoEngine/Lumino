#pragma once
#include <LuminoC/lumino.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace particle_sample {

struct Range {
    float min = 0.0f;
    float max = 0.0f;
};

struct Color {
    float r, g, b, a;
};

template <class T> struct Key {
    float time;
    T value;
};
using SizeKey = Key<float>;
using ColorKey = Key<Color>;
enum class Shape : uint32_t { Circle = 1, Box = 2, CameraRect = 3 };
enum class Texture { Dot, Streak, Petal };

/** テクスチャの大きさ (px) */
inline void GetTextureSize(Texture kind, int& width, int& height) {
    switch (kind) {
        case Texture::Dot: width = 32; height = 32; return;
        case Texture::Streak: width = 4; height = 32; return;
        default: width = 48; height = 64; return;
    }
}

/** このサンプルで使う設定です。(位置と速度は Y-Up、サイズ 1 はテクスチャ 1 枚分) */
struct EmitterPreset {
    uint32_t capacity = 256;
    float rate = 0.0f;
    uint32_t burstCount = 0;
    float burstInterval = 3.0f;
    Shape shape = Shape::Circle;
    /** カメラ矩形の上端から放出する帯の割合 (0 は上辺だけ、1 は矩形全体) */
    float cameraBand = 1.0f;
    float radius = 0.0f;
    float offsetX = 0.0f, offsetY = 0.0f;
    float width = 0.0f, height = 0.0f;
    Range lifetime{1.0f, 1.0f};
    Range size{1.0f, 1.0f};
    Range velocityX, velocityY;
    float accelX = 0.0f, accelY = 0.0f;
    Range swayAmplitude;
    Range swayPeriod{2.0f, 4.0f};
    /** 度 (X, Y, Z の順。Z, X, Y の順に回す) */
    Range rotation[3];
    /** 度/秒 (X, Y, Z の順) */
    Range angularVelocity[3];
    /** カメラ矩形から放出するときの z の範囲 */
    Range zRange;
    /** 0 は正射影、正の値なら透視投影の焦点距離 (奥から手前の順に並べ替えて描く) */
    float focalLength = 0.0f;
    std::vector<SizeKey> sizeOverLife{{0.0f, 1.0f}, {1.0f, 0.0f}};
    std::vector<ColorKey> colorOverLife{
        {0.0f, {1.0f, 1.0f, 1.0f, 1.0f}},
        {1.0f, {1.0f, 1.0f, 1.0f, 0.0f}}};
    Texture texture = Texture::Dot;
    LNBlendMode blend = LN_BLEND_MODE_ADD;
    bool alignVelocity = false;
    float lengthScale = 1.0f, speedScale = 0.0f;
    bool killOutsideCamera = false;
};

struct EffectPreset {
    const char* name;
    float prewarm;
    float x, y;
    std::vector<EmitterPreset> emitters;
};

inline void Check(LNResult result, const char* operation) {
    if (result != LN_OK) {
        throw std::runtime_error(std::string(operation) + ": " + std::to_string(result));
    }
}

/** 作成したハンドルを、エラーで抜けた場合も解放します。(借用ハンドルには使わない) */
struct Handle {
    LNHandle value = LN_NULL_HANDLE;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        if (value != LN_NULL_HANDLE) {
            LNObject_Release(value);
        }
    }
};

/** シーンのリソースを解放する前に、送信済みの GPU コマンドの完了を待ちます。 */
struct GpuIdleScope {
    LNHandle context;
    ~GpuIdleScope() { LNGraphicsContext_WaitIdle(context); }
};

/** 定義とコマンドをリトルエンディアンで書き込みます。(構造体のパディングには依存しない) */
struct BinaryWriter {
    std::vector<uint8_t> bytes;

    void u16(uint16_t value) {
        bytes.push_back(static_cast<uint8_t>(value));
        bytes.push_back(static_cast<uint8_t>(value >> 8));
    }
    void u32(uint32_t value) {
        u16(static_cast<uint16_t>(value));
        u16(static_cast<uint16_t>(value >> 16));
    }
    void f32(float value) {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        u32(bits);
    }
    void vec3(float x, float y, float z = 0.0f) {
        f32(x);
        f32(y);
        f32(z);
    }
    void color(const Color& c) {
        f32(c.r);
        f32(c.g);
        f32(c.b);
        f32(c.a);
    }
    void scalar(uint32_t kind = 0, float a = 0.0f, float b = 0.0f, int32_t curve = -1) {
        u32(kind);
        u32(0);
        f32(a);
        f32(b);
        u32(static_cast<uint32_t>(curve));
        u32(UINT32_MAX);
    }
    void range(Range value) { scalar(2, value.min, value.max); }
    /** 0 - 0 の範囲は使わない値として書き込みます。 */
    void optionalRange(Range value) {
        if (value.min == 0.0f && value.max == 0.0f) {
            scalar();
        }
        else {
            range(value);
        }
    }
    void colorValue(int32_t gradient = -1) {
        u32(gradient < 0 ? 0 : 3);
        u32(0);
        color({1, 1, 1, 1});
        color({1, 1, 1, 1});
        u32(static_cast<uint32_t>(gradient));
    }
    void command(LNParticleCommand op, uint16_t payloadBytes) {
        u16(static_cast<uint16_t>(op));
        u16(payloadBytes);
    }
    void submit(LNHandle world) const {
        Check(
            LNParticleWorld_Submit(world, bytes.data(), static_cast<uint32_t>(bytes.size())),
            "LNParticleWorld_Submit");
    }
};

inline float Lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline Color Lerp(Color a, Color b, float t) {
    return {Lerp(a.r, b.r, t), Lerp(a.g, b.g, t), Lerp(a.b, b.b, t), Lerp(a.a, b.a, t)};
}

template <class T> T SampleKeys(const std::vector<Key<T>>& keys, float t) {
    if (t <= keys.front().time) return keys.front().value;
    for (size_t i = 1; i < keys.size(); ++i) {
        if (t < keys[i].time) {
            const auto& a = keys[i - 1];
            const auto& b = keys[i];
            return Lerp(a.value, b.value, (t - a.time) / (b.time - a.time));
        }
    }
    return keys.back().value;
}

/**
 * サンプルの設定を LNPE バイナリに変換します。
 * luminojs の compileParticleEffect と同じ LNPE v1 形式で、各エミッタに描画器を 1 つ付けます。
 * このサンプルで使わない機能は無効値または既定値を出力します。
 */
inline std::vector<uint8_t> CompileEffect(const EffectPreset& effect) {
    BinaryWriter w;
    const uint32_t count = static_cast<uint32_t>(effect.emitters.size());
    w.u32(0x45504E4C);
    w.u32(1); // 識別子とバージョン
    w.u32(0); // 公開パラメータは使わない
    w.u32(count);
    for (const auto& e : effect.emitters) {
        w.u32(0);
        w.f32(0);
        w.f32(1); // 寿命の割合を横軸にしたサイズカーブ
        for (int i = 0; i < 64; ++i) {
            w.f32(SampleKeys(e.sizeOverLife, i / 63.0f));
        }
    }
    w.u32(count);
    for (const auto& e : effect.emitters) {
        for (int i = 0; i < 64; ++i) {
            w.color(SampleKeys(e.colorOverLife, i / 63.0f));
        }
    }
    w.u32(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& e = effect.emitters[i];
        w.u32(e.capacity);
        w.u32(0); // ワールド空間でシミュレーションする
        w.u32(e.rate > 0.0f ? 1 : 0);
        w.scalar(1, e.rate, e.rate);
        w.f32(0);
        w.u32(e.burstCount > 0 ? 1 : 0);
        if (e.burstCount > 0) {
            w.f32(0);
            w.scalar(1, static_cast<float>(e.burstCount));
            w.scalar(1, e.burstInterval);
            w.u32(0); // バーストを無限に繰り返す
        }
        w.u32(static_cast<uint32_t>(e.shape));
        w.vec3(e.offsetX, e.offsetY);
        w.f32(e.radius);
        w.vec3(e.width, e.height);
        w.u32(3);
        w.f32(e.cameraBand);
        w.f32(48);
        w.f32(e.zRange.min);
        w.f32(e.zRange.max);
        w.range(e.lifetime);
        w.range(e.size);
        for (const auto& r : e.rotation) {
            w.optionalRange(r);
        }
        w.colorValue();
        w.range(e.velocityX);
        w.range(e.velocityY);
        w.scalar();
        for (const auto& r : e.angularVelocity) {
            w.optionalRange(r);
        }
        w.u32(1);
        w.u32(0);
        w.vec3(e.accelX, e.accelY);
        w.vec3(0, 0);
        w.u32(UINT32_MAX);
        for (int axis = 0; axis < 3; ++axis) {
            w.scalar(); // 寿命に応じた速度の上書きは使わない
        }
        w.u32(e.swayAmplitude.max > 0 ? 1 : 0);
        w.u32(0);
        w.u32(0);
        w.range(e.swayAmplitude);
        w.range(e.swayPeriod);
        w.u32(0);
        w.scalar();
        w.f32(1); // 速度制限なし
        w.scalar(3, 0, 0, static_cast<int32_t>(i));
        w.scalar();
        w.colorValue(static_cast<int32_t>(i));
        w.u32(e.killOutsideCamera ? 1 : 0);
        w.u32(0xF);
        w.f32(64);
        w.u32(1);
        w.f32(0.5f);
        w.f32(0.5f);
        w.u32(e.alignVelocity ? 1 : 0);
        w.f32(e.speedScale);
        w.f32(e.lengthScale);
        w.u32(0);
        w.u32(1);
        w.u32(1);
        w.u32(0);
        w.u32(0);
        w.u32(0);
        w.f32(1);
        w.f32(10);
        w.u32(0); // フリップブックなし
        w.u32(0);
        const bool perspective = e.focalLength > 0.0f;
        w.u32(perspective ? 1 : 0);
        w.f32(perspective ? e.focalLength : 1000);
        w.u32(perspective ? 1 : 0);
    }
    return w.bytes;
}

/** 光の粒、雨筋、花弁のテクスチャを assets から読み込みます。 */
inline void LoadTexture(LNHandle context, Texture kind, Handle& texture) {
    const char* paths[] = {
        ASSETS_DIR "/ParticleDot.png", ASSETS_DIR "/ParticleStreak.png", ASSETS_DIR "/ParticlePetal.png"};
    Check(
        LNTexture2D_LoadFromFile(context, paths[static_cast<size_t>(kind)], &texture.value),
        "LNTexture2D_LoadFromFile");
}

} // namespace particle_sample
