#include <LuminoCore/CoreInstance.hpp>
#include <LuminoCore/Runtime/ObjectRegistry.hpp>
#include <LuminoCore/Object.hpp>

namespace ln {

Object::~Object() {
    // ランタイムを使わずに作ったオブジェクト (単体テストなど) は登録されていない
    if (auto* core = CoreInstance::instance()) {
        core->objectRegistry()->unregister(this);
    }
}

} // namespace ln
