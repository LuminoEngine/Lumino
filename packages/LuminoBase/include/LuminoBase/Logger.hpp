#pragma once
#include "Common.hpp"

#ifdef _MSC_VER
#define LN_FUNC_SIG __FUNCTION__
#else
#define LN_FUNC_SIG __PRETTY_FUNCTION__
#endif

//------------------------------------------------------------------------------
// ログ出力マクロ
//------------------------------------------------------------------------------

// 破棄されるログの引数を評価しないよう、呼び出し側で短絡する
#define LN_LOG_IMPL(level, ...) \
    do { \
        if (::ln::Logger::shouldLog(level)) { \
            ::ln::Logger::log(::ln::LogLocation{__FILE__, __LINE__, LN_FUNC_SIG}, level, __VA_ARGS__); \
        } \
    } while (0)

#define LN_LOG_TRACE(...)   LN_LOG_IMPL(LN_LOG_LEVEL_TRACE,   __VA_ARGS__)
#define LN_LOG_DEBUG(...)   LN_LOG_IMPL(LN_LOG_LEVEL_DEBUG,   __VA_ARGS__)
#define LN_LOG_VERBOSE(...) LN_LOG_IMPL(LN_LOG_LEVEL_VERBOSE, __VA_ARGS__)
#define LN_LOG_INFO(...)    LN_LOG_IMPL(LN_LOG_LEVEL_INFO,    __VA_ARGS__)
#define LN_LOG_WARNING(...) LN_LOG_IMPL(LN_LOG_LEVEL_WARNING, __VA_ARGS__)
#define LN_LOG_ERROR(...)   LN_LOG_IMPL(LN_LOG_LEVEL_ERROR,   __VA_ARGS__)
#define LN_LOG_FATAL(...)   LN_LOG_IMPL(LN_LOG_LEVEL_FATAL,   __VA_ARGS__)

namespace ln {

// ログレベルは C API と共通の LNLogLevel (lumino_types.h) を使う
// enum を二重定義すると値の同期が必要になるため、定義は一本化している

/** ソースコード上の位置情報 */
struct LogLocation {
    const char* file;
    int         line;
    const char* func;

    constexpr LogLocation(const char* f, int l, const char* fn)
        : file(f), line(l), func(fn) {}
};

/**
 * ログ出力のカスタムコールバックです。
 *
 * 登録されている場合、Logger は stderr へは出力せず、このコールバックへログ情報を渡します。
 *
 * level   : ログレベル
 * file    : ソースファイル名 (basename のみ)
 * line    : 行番号
 * func    : 関数名
 * message : printf 展開済みのメッセージ文字列 (UTF-8)
 */
using LogCallback = void (*)(LNLogLevel level, const char* file, int line,
                              const char* func, const char* message);

/**
 * ログ出力を制御するクラスです。
 * ログの出力には、通常は LN_LOG_INFO などのマクロを使用します。
 *
 * @example
 * ```
 * LN_LOG_INFO("maxImageDimension1D: %u", maxImageDimension1D);
 * ```
 */
class Logger {
public:
    /** ログ出力レベルを設定します。(設定レベル未満のログは破棄される) */
    static void setLevel(LNLogLevel level);

    /** ログ出力レベルを取得します。 */
    static LNLogLevel level();

    /** 指定レベルのログを出力するかどうかを判定します。 */
    static bool shouldLog(LNLogLevel level);

    /**
     * カスタムコールバックを登録します。
     * 登録中は stderr へは出力しません。nullptr を渡すと登録を解除します。
     */
    static void setCallback(LogCallback cb);

    /** ログを出力します。(printf 互換の書式指定子を使用できる) */
    static void log(LogLocation location, LNLogLevel level, const char* format, ...);

    /** @internal */
    static const char* getBaseName(const char* path);
};

} // namespace ln
