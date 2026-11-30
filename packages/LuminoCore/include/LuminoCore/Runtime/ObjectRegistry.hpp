#pragma once

#include "../Common.hpp"
#include "../Object.hpp"

namespace ln {

/** ハンドル型です。(上位 16bit が世代番号、下位 16bit がスロットインデックス) */
using LNHandle = uint32_t;

/** C-API で公開するオブジェクトを世代番号付きハンドルで管理します。 */
class ObjectRegistry {
    // ADR: ポインタ vs ハンドル
    // 次の理由で、ハンドルを採用している
    // | 観点 | ポインタ (`void*`) | ハンドル (`int32_t`) |
    // |---|---|---|
    // | スクリプト言語との互換性 | JavaScript の `Number` は 53bit 精度。64bit ポインタは欠落する | 32bit 整数なら問題なし |
    // | セキュリティ | 内部メモリアドレスが外部に漏れる | アドレス空間が隠蔽される |
    // | バリデーション | 不正ポインタ検出が困難 | 範囲チェック＋世代番号で検証可能 |
    // | シリアライズ | ポインタは永続化不可 | ハンドルはセーブ/リプレイ対象にできる |
    // | デバッグ | アドレスは読みにくい | 小さな整数は追いやすい |

public:
    ObjectRegistry();
    ~ObjectRegistry();

    /** オブジェクトを登録してハンドルを返します。(レジストリが所有権を持つ) */
    LNHandle registerObject(Object* obj);
    LNHandle wrapOrRegisterObject(Object* obj);

    /** ハンドルからオブジェクトを取得します。(無効なハンドルは nullptr) */
    Object* resolve(LNHandle handle) const;

    /** ハンドルから指定した型のオブジェクトを取得します。 */
    template <typename T>
    T* resolve(LNHandle handle) const {
        return static_cast<T*>(resolve(handle));
    }

    /**
     * ハンドルに対応するオブジェクトの所有権を解放します。
     * 他に参照がなければオブジェクトは破棄されます。
     * 無効なハンドルの場合は false を返します。
     */
    bool release(LNHandle handle);

    /** スロットをクリーンアップします。(オブジェクトのデストラクタから呼ばれる) */
    void unregister(Object* obj);

    /** 登録されているオブジェクト数を取得します。 */
    size_t size() const;

    /** ハンドルユーティリティ */
    static LNHandle makeHandle(uint16_t index, uint16_t generation) {
        return (static_cast<uint32_t>(generation) << 16) | static_cast<uint32_t>(index);
    }
    static uint16_t handleIndex(LNHandle handle) {
        return static_cast<uint16_t>(handle & 0xFFFF);
    }
    static uint16_t handleGeneration(LNHandle handle) {
        return static_cast<uint16_t>(handle >> 16);
    }

private:
    struct Slot {
        Object* object;
        uint16_t generation = 1;
    };

    mutable std::mutex m_mutex;
    std::vector<Slot> m_slots;
    std::vector<uint16_t> m_freeList;
};

} // namespace ln
