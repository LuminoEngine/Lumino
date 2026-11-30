// Copyright (c) 2019+ lriki. Distributed under the MIT license.
#pragma once

#include "Common.hpp"

namespace ln {
namespace shader {

/** WGSL 検証で得られた 1 件の診断メッセージです。 */
struct WgslDiagnostic {
    enum class Severity {
        Error,
        Warning,
        Info,
    };

    Severity severity = Severity::Error;
    uint64_t line = 0;   // 生成された WGSL 上の行番号 (1 始まり)
    uint64_t column = 0; // 生成された WGSL 上の桁番号 (1 始まり)
    std::string message;
};

/** WGSL 検証の結果です。 */
struct WgslValidationReport {
    /** エラーが 1 件以上あったかどうか */
    bool failed = false;

    /** 行番号付きの構造化された診断メッセージ */
    std::vector<WgslDiagnostic> diagnostics;

    /**
     * 検証バックエンドが返した整形済みテキスト
     * 該当行のソース抜粋やノートを含むため、そのままエラーメッセージに載せられる。
     */
    std::string detail;
};

/**
 * 生成された WGSL を Dawn で検証します。
 *
 * Slang は WGSL の制約 (textureSample を uniform control flow から呼ぶなど) を検査しません。
 * そのような不正をコンパイル時に検出するために使います。
 * Dawn の Null バックエンドを使うため、GPU の無い CI やヘッドレス環境でも動作します。
 *
 * LUMINO_SHADER_VALIDATE_WGSL が定義されたビルドでのみ使えます。
 * 使えない場合は available() が false を返し、create() はエラーになります。
 */
class WgslValidator final {
public:
    /** このビルドで WGSL 検証が利用可能かどうかを取得します。 */
    static bool available();

    static Result<std::unique_ptr<WgslValidator>> create();

    ~WgslValidator();

    WgslValidator(const WgslValidator&) = delete;
    WgslValidator& operator=(const WgslValidator&) = delete;

    /**
     * WGSL のソースコードを検証します。
     *
     * @param wgsl    WGSL のソースコード (NUL 終端でなくてよい)
     * @param length  wgsl のバイト数
     * @param label   診断メッセージ中で使う識別名 (エントリポイント名など)
     * @return 検証を実行できた場合はレポート、検証自体が実行できなかった場合はエラー
     */
    Result<WgslValidationReport> validate(const char* wgsl, size_t length, const std::string& label);

private:
    WgslValidator();
    VoidResult init();

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace shader
} // namespace ln
