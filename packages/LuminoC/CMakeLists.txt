#===============================================================================
# LuminoC
#===============================================================================
project(LuminoC)

#-------------------------------------------------------------------------------
# Emscripten - WebAssembly ビルド
#-------------------------------------------------------------------------------
# LuminoBase と LuminoCore は静的ライブラリとしてリンクする
# webgpu ターゲットはルートの CMakeLists.txt で WebGPU-distribution から設定される
if(EMSCRIPTEN)
    set(LN_WEB_SOURCES
        src/LuminoAPI.cpp
    )

    add_executable(${PROJECT_NAME} ${LN_WEB_SOURCES})
    target_include_directories(${PROJECT_NAME} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_17)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".mjs")

    # LuminoCore は LuminoBase, tl::expected, emdawnwebgpu_c を推移的に提供する
    target_link_libraries(${PROJECT_NAME} PRIVATE LuminoCore)

    # LuminoAPI.cpp が必要とする LuminoCore のプライベートヘッダ (RHI)
    target_include_directories(${PROJECT_NAME} PRIVATE
        ${Lumino_SOURCE_DIR}/packages/LuminoCore/src
    )

    # Emscripten のリンクフラグ
    set(LN_EM_LINK_FLAGS "")
    string(APPEND LN_EM_LINK_FLAGS " -sWASM=1")
    string(APPEND LN_EM_LINK_FLAGS " -sMODULARIZE=1")
    string(APPEND LN_EM_LINK_FLAGS " -sEXPORT_NAME=\"${PROJECT_NAME}\"")
    string(APPEND LN_EM_LINK_FLAGS " -sEXPORT_ES6=1")
    string(APPEND LN_EM_LINK_FLAGS " -sENVIRONMENT=web")
    string(APPEND LN_EM_LINK_FLAGS " -sNO_FILESYSTEM=1")
    string(APPEND LN_EM_LINK_FLAGS " -sALLOW_MEMORY_GROWTH=1")
    string(APPEND LN_EM_LINK_FLAGS " -sNO_EXIT_RUNTIME=1")
    string(APPEND LN_EM_LINK_FLAGS " -sDISABLE_EXCEPTION_CATCHING=1")

    # EXPORTED_RUNTIME_METHODS で Module.ccall(), Module.cwrap() を使えるようにする
    # 未指定の場合、これらは使えない
    # cwrap は ccall を function() でラップするだけ
    # ccall を使わなくても Module["_myFunction"].apply(...) で C 関数を呼び出せる
    # ただし ccall には string や array の変換ユーティリティがある
    string(APPEND LN_EM_LINK_FLAGS " -sEXPORTED_RUNTIME_METHODS=\"['ccall','cwrap','HEAPU8','HEAPU32','HEAPF32','UTF8ToString']\"")
    string(APPEND LN_EM_LINK_FLAGS " -sEXPORTED_FUNCTIONS=\"['_malloc','_free']\"")
    # WebGPU の非同期処理 (RequestAdapter, RequestDevice など) がイベントループへ制御を戻すため、ASYNCIFY が必要
    string(APPEND LN_EM_LINK_FLAGS " -sASYNCIFY=1")
    # WebGL2 バックエンドが使う GLES3 / html5_webgl の実装をリンクする
    string(APPEND LN_EM_LINK_FLAGS " -sMAX_WEBGL_VERSION=2")
    # 最適化レベルは CMAKE_BUILD_TYPE に連動させる
    # Debug: ソースマップ付きでデバッグできるよう最適化を無効化する
    # Release: -O2
    # TODO: -O3 や -flto への引き上げを検討したい
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        string(APPEND LN_EM_LINK_FLAGS " -O0")
        string(APPEND LN_EM_LINK_FLAGS " -g3")
    else()
        string(APPEND LN_EM_LINK_FLAGS " -O2")
    endif()
    set_target_properties(${PROJECT_NAME} PROPERTIES LINK_FLAGS "${LN_EM_LINK_FLAGS}")

    return()
endif()

#-------------------------------------------------------------------------------
# Desktop build
#-------------------------------------------------------------------------------

#-------------------------------------------------------------------------------
# Sources
#-------------------------------------------------------------------------------
file(GLOB LN_LOCAL_SOURCES
    src/pch.hpp
    src/*.cpp
    src/*.hpp
    include/${PROJECT_NAME}/*.h
)
source_group("" FILES ${LN_LOCAL_SOURCES})

#-------------------------------------------------------------------------------
# Targets
#-------------------------------------------------------------------------------
add_library(
    ${PROJECT_NAME} SHARED
    ${LN_LOCAL_SOURCES}
)
target_compile_definitions(${PROJECT_NAME} PRIVATE LUMINO_BUILD_DLL)
target_link_libraries(
    ${PROJECT_NAME} PRIVATE
    LuminoBase
    LuminoCore)
target_include_directories(
    ${PROJECT_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/pch.hpp)

# WebGPU
if(LN_ENABLE_WEBGPU)
    target_link_libraries(${PROJECT_NAME} PRIVATE webgpu)
    target_copy_webgpu_binaries(${PROJECT_NAME})
endif()

#-------------------------------------------------------------------------------
# Tests
#-------------------------------------------------------------------------------
if(LUMINO_BUILD_TESTS)
    add_subdirectory(test)
endif()

#-------------------------------------------------------------------------------
# Examples
#-------------------------------------------------------------------------------
if(LUMINO_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
