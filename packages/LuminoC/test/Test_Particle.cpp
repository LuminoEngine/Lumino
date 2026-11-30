#include "pch.hpp"
#include <LuminoC/lumino.h>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

//------------------------------------------------------------------------------
// パーティクルの C-API (GPU を使わない部分)。
//------------------------------------------------------------------------------

namespace {

/** luminojs が出力した LuminoCore と共通のテストデータを読み込みます。 */
std::vector<uint8_t> loadParticleFixture(const char* name) {
    const std::string path = std::string(LN_REPO_ROOT_DIR) + "/packages/LuminoCore/test/assets/" + name;
    std::ifstream file(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

/** LNParticleCommand のコマンドバッファを組み立てます。 */
struct ParticleCommands {
    std::vector<uint8_t> bytes;

    ParticleCommands& op(uint16_t code, std::initializer_list<uint32_t> words) {
        const uint16_t len = static_cast<uint16_t>(words.size() * 4);
        for (uint16_t v : {code, len}) {
            bytes.push_back(v & 0xFF);
            bytes.push_back(v >> 8);
        }
        for (uint32_t w : words) {
            for (int i = 0; i < 4; ++i) {
                bytes.push_back((w >> (i * 8)) & 0xFF);
            }
        }
        return *this;
    }
};

constexpr uint32_t kInstance = (1u << 16) | 0;

} // namespace

class Test_Particle : public ::testing::Test {
protected:
    LNHandle m_desc = LN_NULL_HANDLE;
    LNHandle m_world = LN_NULL_HANDLE;

    void SetUp() override {
        const auto data = loadParticleFixture("particle-sample.lnpe");
        ASSERT_FALSE(data.empty());
        ASSERT_EQ(LN_OK, LNParticleEffectDesc_CreateFromBinary(data.data(), static_cast<uint32_t>(data.size()), &m_desc));
        LNParticleWorldSettings settings = {10000, 8, 60.0f};
        ASSERT_EQ(LN_OK, LNParticleWorld_Create(&settings, &m_world));
    }

    void TearDown() override {
        if (m_world != LN_NULL_HANDLE) {
            LNObject_Release(m_world);
        }
        if (m_desc != LN_NULL_HANDLE) {
            LNObject_Release(m_desc);
        }
    }
};

TEST_F(Test_Particle, RejectsMalformedBinary) {
    auto data = loadParticleFixture("particle-sample.lnpe");
    LNHandle h = LN_NULL_HANDLE;
    ASSERT_EQ(LN_ERROR_INVALID_ARGUMENT, LNParticleEffectDesc_CreateFromBinary(data.data(), 8, &h));
    data[4] = 99; // バージョン
    ASSERT_EQ(LN_ERROR_NOT_SUPPORTED, LNParticleEffectDesc_CreateFromBinary(data.data(), static_cast<uint32_t>(data.size()), &h));
    ASSERT_EQ(LN_ERROR_INVALID_ARGUMENT, LNParticleEffectDesc_CreateFromBinary(nullptr, 0, &h));
    ASSERT_EQ(LN_NULL_HANDLE, h);
}

TEST_F(Test_Particle, SetTextureSizeValidatesArguments) {
    ASSERT_EQ(LN_OK, LNParticleEffectDesc_SetTextureSize(m_desc, 1, 32, 32));
    ASSERT_EQ(LN_ERROR_INVALID_ARGUMENT, LNParticleEffectDesc_SetTextureSize(m_desc, 2, 32, 32));
    ASSERT_EQ(LN_ERROR_INVALID_ARGUMENT, LNParticleEffectDesc_SetTextureSize(m_desc, 0, 0, 32));
}

TEST_F(Test_Particle, HandleOfAnotherTypeIsRejected) {
    // ワールドの API に定義のハンドルを渡しても、型を確かめて INVALID_HANDLE を返す (クラッシュしない)。
    ASSERT_EQ(LN_ERROR_INVALID_HANDLE, LNParticleWorld_Update(m_desc, 0.1f));
    ASSERT_EQ(LN_ERROR_INVALID_HANDLE, LNParticleEffectDesc_SetTextureSize(m_world, 0, 1, 1));
    const LNParticleWorldSharedState* state = nullptr;
    ASSERT_EQ(LN_ERROR_INVALID_HANDLE, LNParticleWorld_GetSharedState(m_desc, &state));
}

TEST_F(Test_Particle, SubmitUpdateAndSharedState) {
    const LNParticleWorldSharedState* state = nullptr;
    ASSERT_EQ(LN_OK, LNParticleWorld_GetSharedState(m_world, &state));
    ASSERT_NE(nullptr, state);
    ASSERT_EQ(8u, state->instanceCount);

    ParticleCommands cmd;
    const float rect[4] = {0, -720, 1280, 720};
    uint32_t rectBits[4];
    std::memcpy(rectBits, rect, sizeof(rect));
    cmd.op(LN_PARTICLE_COMMAND_SET_CAMERA_RECT, {rectBits[0], rectBits[1], rectBits[2], rectBits[3]});
    cmd.op(LN_PARTICLE_COMMAND_SPAWN, {kInstance, m_desc, 42});
    ASSERT_EQ(LN_OK, LNParticleWorld_Submit(m_world, cmd.bytes.data(), static_cast<uint32_t>(cmd.bytes.size())));
    EXPECT_EQ(kInstance, state->instances[0].instance);
    EXPECT_EQ(static_cast<uint32_t>(LN_PARTICLE_INSTANCE_ALIVE), state->instances[0].flags);

    for (int i = 0; i < 120; ++i) {
        ASSERT_EQ(LN_OK, LNParticleWorld_Update(m_world, 1.0f / 60.0f));
    }
    EXPECT_GT(state->instances[0].particleCount, 0u);
    EXPECT_EQ(state->instances[0].particleCount, state->particleCount);

    // Lumino の Test_Particle / luminojs の smoke テストと同じ手順なので、同じハッシュになる。
    uint32_t hash = 0;
    ASSERT_EQ(LN_OK, LNParticleWorld_GetStateHash(m_world, kInstance, &hash));
    EXPECT_EQ(0xbb31d46au, hash);

    ParticleCommands stop;
    stop.op(LN_PARTICLE_COMMAND_STOP, {kInstance, LN_PARTICLE_STOP_MODE_CLEAR});
    ASSERT_EQ(LN_OK, LNParticleWorld_Submit(m_world, stop.bytes.data(), static_cast<uint32_t>(stop.bytes.size())));
    EXPECT_EQ(static_cast<uint32_t>(LN_PARTICLE_INSTANCE_DESTROYED), state->instances[0].flags);
    EXPECT_EQ(0u, state->particleCount);
}

TEST_F(Test_Particle, MalformedCommandIsRejected) {
    ParticleCommands cmd;
    cmd.op(LN_PARTICLE_COMMAND_SPAWN, {kInstance, m_desc, 1});
    cmd.bytes.pop_back();
    ASSERT_EQ(LN_ERROR_INVALID_ARGUMENT,
              LNParticleWorld_Submit(m_world, cmd.bytes.data(), static_cast<uint32_t>(cmd.bytes.size())));
}

TEST_F(Test_Particle, StructSizesAreRegistered) {
    for (const char* name : {"LNParticleWorldSettings", "LNParticleInstanceState", "LNParticleWorldSharedState"}) {
        uint32_t size = 0;
        ASSERT_EQ(LN_OK, LNDebug_GetStructSize(name, &size)) << name;
        ASSERT_GT(size, 0u) << name;
    }
}
