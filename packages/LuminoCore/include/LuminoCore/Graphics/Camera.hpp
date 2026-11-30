#pragma once
#include "../Common.hpp"

namespace ln {

/** 
 * ビュー行列とプロジェクション行列を保持するカメラです。
 */
class Camera {
public:
    Camera();

    /** ビュー行列を直接設定します。 */
    void setViewMatrix(const Matrix4x4& m) { m_viewMatrix = m; }

    /** プロジェクション行列を直接設定します。 */
    void setProjectionMatrix(const Matrix4x4& m) { m_projMatrix = m; }

    /** 視点の位置、注視点、上方向からビュー行列を作成して設定します。 */
    void setLookAt(const Vector3& eye, const Vector3& target, const Vector3& up = Vector3::unitY());

    /** ターゲットの周りを回転するビュー行列を作成して設定します。 */
    void setOrbit(const Vector3& target, float distance, float yaw, float pitch);

    /** 透視投影行列を作成して設定します。 */
    void setPerspective(float fovY, float aspect, float nearClip, float farClip);

    /** 正射影行列を作成して設定します。 */
    void setOrthographic(float width, float height, float nearClip, float farClip);

    /**
     * 2D 用の正射影行列を作成して設定します。
     * pivot (0..1) で原点の位置を指定します。(0,0) で左上、(0.5,0.5) で画面中央、(1,1) で右下です。
     * ビュー行列は単位行列に設定されます。
     * このカメラで描画するスプライトは、左上原点、Y 軸下向きで生成されます。
     */
    void setOrthographic2D(float width, float height, float nearClip, float farClip,
                           float pivotX = 0.0f, float pivotY = 0.0f);

    /** 2D モード (setOrthographic2D 使用) かどうかを取得します。 */
    bool is2D() const { return m_is2D; }

    /** 2D モードフラグを設定します。 */
    void setIs2D(bool value) { m_is2D = value; }

    const Matrix4x4& viewMatrix() const { return m_viewMatrix; }
    const Matrix4x4& projectionMatrix() const { return m_projMatrix; }
    Matrix4x4 viewProjectionMatrix() const;

private:
    Matrix4x4 m_viewMatrix = Matrix4x4::identity();
    Matrix4x4 m_projMatrix = Matrix4x4::identity();
    bool      m_is2D       = false;
};

} // namespace ln
