#ifndef RAPTURE__CAPSULE3D_H
#define RAPTURE__CAPSULE3D_H

#include <rapture/scene/instances/PrimitiveMesh3D.h>

namespace Rapture {

/**
 * @brief An upright capsule, two units tall and one across before its transform scales it.
 */
class Capsule3D : public PrimitiveMesh3D {
  public:
    Capsule3D(Scene &scene, std::string_view name);

    static const TypeInfo &staticType();
    const TypeInfo &type() const override;
};

} // namespace Rapture

#endif // RAPTURE__CAPSULE3D_H
