/**
 * ClearScreen.c
 *
 * C-API だけを使って画面をクリアするサンプル。
 */
#include <LuminoC/lumino.h>
#include <stdio.h>

#define WINDOW_W 1280
#define WINDOW_H 720

int main(void) {
    // Lumino を初期化する
    // ほとんどの API 関数は LNResult を返す
    // 以降のサンプルではエラーチェックを省略している
    LNInstanceInitializeSettings settings = {};
    settings.preferredBackend = LN_GRAPHICS_BACKEND_VULKAN;
    LNResult result = LNInstance_Initialize(&settings);
    if (result != LN_OK) {
        fprintf(stderr, "LNInstance_Initialize failed: %d\n", result);
        return 1;
    }

    // ウィンドウを作成し、関連づいた GraphicsContext を取得する
    LNHandle window = LN_NULL_HANDLE;
    LNHandle graphicsContext = LN_NULL_HANDLE;
    LNWindow_Create("Lumino - Clear Screen", WINDOW_W, WINDOW_H, &window);
    LNWindow_GetGraphicsContext(window, &graphicsContext);

    // メインループ
    LNBool quit = LN_FALSE;
    while (!quit) {
        // イベント処理 (定期的に呼び出す必要がある)
        // ウィンドウが閉じられると quit が LN_TRUE になる
        LNWindow_ProcessEvents(window, &quit);

        // フレーム開始 (バックバッファはウィンドウサイズに合わせて準備される)
        LNHandle renderer, colorBuffer, depthBuffer;
        LNGraphicsContext_BeginFrame(graphicsContext, WINDOW_W, WINDOW_H, &renderer, &colorBuffer, &depthBuffer);

        // レンダーパス開始 (ライトグリーンでクリア)
        LNRenderPassDesc rpDesc = {};
        LNRenderPassDesc_Init(&rpDesc);
        rpDesc.colorAttachments[0].clearColor[0] = 0.60f;
        rpDesc.colorAttachments[0].clearColor[1] = 0.85f;
        rpDesc.colorAttachments[0].clearColor[2] = 0.60f;
        rpDesc.colorAttachments[0].clearColor[3] = 1.0f;
        rpDesc.colorAttachments[0].loadOp = LN_LOAD_OP_CLEAR;
        LNRenderer_BeginRenderPass(renderer, graphicsContext, &rpDesc, LN_NULL_HANDLE);

        // クリアするだけなので描画コマンドは無い

        // レンダーパス終了
        LNRenderer_EndRenderPass(renderer);

        // フレーム終了と画面表示 (Submit と Present は内部で行われる)
        LNGraphicsContext_EndFrame(graphicsContext);
    }

    // リソースを解放する
    // 解放が必要なのは "Create" という名前の関数で作成したオブジェクトだけ
    // LNWindow_GetGraphicsContext などで取得したハンドルは解放しなくてよい
    LNObject_Release(window);

    // Lumino を終了する
    LNInstance_Terminate();
    return 0;
}
