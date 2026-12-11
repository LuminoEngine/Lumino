#include <LuminoBase/Logger.hpp>

namespace {
std::vector<LNLogLevel> g_captured;
const LNLogLevel g_initialLevel = ln::Logger::level();  // static 初期値

void captureLog(LNLogLevel level, const char* file, int line,
                const char* func, const char* message) {
    g_captured.push_back(level);
}

} // namespace

class Test_Logger : public ::testing::Test {
protected:
    void SetUp() override {
        g_captured.clear();
        ln::Logger::setCallback(&captureLog);
    }
    void TearDown() override {
        ln::Logger::setCallback(nullptr);
        ln::Logger::setLevel(g_initialLevel);
        g_captured.clear();
    }
};

// 既定レベルは LN_LOG_LEVEL_INFO であること
TEST_F(Test_Logger, DefaultLevelIsInfo) {
    ASSERT_EQ(LN_LOG_LEVEL_INFO, g_initialLevel);
}

// 設定レベル未満のログは破棄され、以上のログは出力されること
TEST_F(Test_Logger, LevelFiltersLowerSeverity) {
    ln::Logger::setLevel(LN_LOG_LEVEL_WARNING);
    LN_LOG_TRACE("trace");
    LN_LOG_INFO("info");
    LN_LOG_WARNING("warning");
    LN_LOG_ERROR("error");
    ASSERT_EQ(2u, g_captured.size());
    ASSERT_EQ(LN_LOG_LEVEL_WARNING, g_captured[0]);
    ASSERT_EQ(LN_LOG_LEVEL_ERROR, g_captured[1]);
}

// LN_LOG_LEVEL_DISABLE はすべてのログを破棄すること
TEST_F(Test_Logger, DisableDiscardsEverything) {
    ln::Logger::setLevel(LN_LOG_LEVEL_DISABLE);
    LN_LOG_TRACE("trace");
    LN_LOG_ERROR("error");
    LN_LOG_FATAL("fatal");
    ASSERT_TRUE(g_captured.empty());
}
