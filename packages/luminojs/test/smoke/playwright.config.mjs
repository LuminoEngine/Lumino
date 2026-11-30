// luminojs WASM スモークテストの Playwright 設定
//
// headless_shell では requestAdapter() が null を返すため、フル Chromium (channel: "chromium") を使う
// --enable-unsafe-swiftshader は、GPU の無い環境でソフトウェア実装の WebGPU へのフォールバックを許可する

import { defineConfig } from "@playwright/test";

// 環境検証用に、Chromium 起動フラグを外から追加できるようにする
// 例: LUMINO_SMOKE_CHROMIUM_ARGS="--disable-gpu" で WebGPU が使えない環境を再現する
const extraArgs = (process.env.LUMINO_SMOKE_CHROMIUM_ARGS ?? "")
    .split(/\s+/)
    .filter(Boolean);

// 環境側に用意された Chromium を使う場合の指定 (CI コンテナにブラウザが事前インストールされている場合など)
const executablePath = process.env.LUMINO_SMOKE_CHROMIUM_EXECUTABLE || undefined;

export default defineConfig({
    // このファイルと同じディレクトリの *.spec.mjs を対象にする
    testDir: ".",
    testMatch: /.*\.spec\.mjs$/,

    // WASM 初期化を含むため直列実行にする
    fullyParallel: false,
    workers: 1,
    retries: 0,

    // WASM は -O0 -g3 でロードに時間がかかるため、長めのタイムアウトにする
    timeout: 60_000,

    forbidOnly: !!process.env.CI,
    reporter: [["list"]],

    use: {
        // フル Chromium を使う (executablePath を指定した場合は channel より優先される)
        channel: executablePath ? undefined : "chromium",
        headless: true,
        launchOptions: {
            executablePath,
            // --enable-unsafe-webgpu: GPU の無い Linux の headless Chromium は既定で WebGPU を公開しないため必要
            args: [
                "--enable-unsafe-webgpu",
                "--enable-unsafe-swiftshader",
                ...extraArgs,
            ],
        },
    },
});
