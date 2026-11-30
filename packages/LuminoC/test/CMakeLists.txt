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
target_compile_definitions(${PROJECT_NAME} PRIVATE
    TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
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
    TEST_FILTER "-Test_Graphics.*:Test_DeviceLost.*"
    DISCOVERY_TIMEOUT 60
)

# 実 GPU 描画を伴うテストは有効なバックエンドごとに "<backend>." 接頭辞と label "gpu-<backend>" を付けて登録する
# WebGL2 はデスクトップでは ANGLE の OpenGL ES 3.0 で動かす
# 特定のバックエンドだけを走らせるには ctest -L gpu-vulkan や ctest -R "^webgpu\." を使う
foreach(backend vulkan webgpu webgl2)
    string(TOUPPER ${backend} BACKEND_UPPER)
    if(LN_ENABLE_${BACKEND_UPPER})
        gtest_discover_tests(${PROJECT_NAME}
            EXTRA_ARGS --backend=${backend}
            TEST_FILTER "Test_Graphics.*:Test_DeviceLost.*"
            TEST_PREFIX "${backend}."
            PROPERTIES LABELS "gpu-${backend}"
            DISCOVERY_TIMEOUT 60
        )
    endif()
endforeach()
