project(LuminoC_test)

#-------------------------------------------------------------------------------
# Sources
#-------------------------------------------------------------------------------
file(GLOB LN_LOCAL_SOURCES *.cpp *.hpp)
source_group("" FILES ${LN_LOCAL_SOURCES})

#-------------------------------------------------------------------------------
# Targets
#-------------------------------------------------------------------------------
add_executable(
    ${PROJECT_NAME}
    ${LN_LOCAL_SOURCES}
)
target_precompile_headers(${PROJECT_NAME} PRIVATE pch.hpp)
target_link_libraries(${PROJECT_NAME} PRIVATE GTest::gtest)

# LuminoC.dll とその実行時依存 DLL のコピーは C-API クライアント共通の設定にまとめてある
# 個別にコピーを書くと slang-compiler.dll のような間接依存を取りこぼす
ln_setup_c_api_client_configurations(${PROJECT_NAME})

#-------------------------------------------------------------------------------
# Tests
#-------------------------------------------------------------------------------
# gtest_discover_tests は実行ファイルを起動するため、依存 DLL のコピーより後ろに置く
#
# DISCOVERY_TIMEOUT: 起動時に GPU バックエンドの DLL をロードするため、テスト列挙だけでも既定の 5 秒に近い時間がかかる
# タイムアウトすると全テストが *_NOT_BUILT になるため、余裕を持たせる
include(GoogleTest)
gtest_discover_tests(${PROJECT_NAME}
    DISCOVERY_TIMEOUT 60
)
