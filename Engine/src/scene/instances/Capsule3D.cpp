#include <rapture/scene/instances/Capsule3D.h>

#include <rapture/assets/asset_manager/ReservedAssets.h>

namespace Rapture {

Capsule3D::Capsule3D(Scene &scene, std::string_view name) : PrimitiveMesh3D(scene, name, RE_PRIMITIVE_CAPSULE_MESH) {}

const TypeInfo &Capsule3D::staticType()
{
    static const TypeInfo type("Capsule3D", &PrimitiveMesh3D::staticType());
    return type;
}

const TypeInfo &Capsule3D::type() const
{
    return staticType();
}

} // namespace Rapture
