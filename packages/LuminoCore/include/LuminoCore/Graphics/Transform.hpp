#pragma once
#include "../Common.hpp"

namespace ln {

/** 位置、回転 (クォータニオン)、スケールを持つ TRS トランスフォームです。 */
struct Transform {
    Vector3    position = Vector3::zero();
    Quaternion rotation = Quaternion::identity();
    Vector3    scale    = Vector3::one();

    /** TRS を合成したワールド行列 (T * R * S) を取得します。 */
    Matrix4x4 matrix() const {
        return Matrix4x4::translate(position)
             * Matrix4x4::fromQuaternion(rotation)
             * Matrix4x4::scale(scale);
    }

    /**
     * 法線変換用の、左上 3x3 の逆転置行列を取得します。
     * 均一スケールでは回転行列と等しくなります。
     */
    Matrix4x4 normalMatrix() const {
        return matrix().inversed().transposed();
    }

    static Transform identity() { return {}; }
};

} // namespace ln
