import { defineConfig } from "vitest/config";

// WASM (LuminoC.mjs/.wasm) に依存しないロジックのみを対象とする
// test/smoke は Playwright (test:smoke) で実行するため、test/unit に限定する
export default defineConfig({
    test: {
        include: ["test/unit/**/*.test.ts"],
    },
});
