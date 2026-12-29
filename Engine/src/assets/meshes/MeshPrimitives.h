#ifndef RAPTURE__MESH_PRIMITIVES_H
#define RAPTURE__MESH_PRIMITIVES_H

#include <rapture/assets/meshes/StaticMesh.h>

#include <cstdint>
#include <memory>
#include <vector>

// A : factory that shits out meshes
// B : inherit from a mesh just for the initialisation after which the mesh takes over <- shit
// C : Composition of a mesh

// Do we generate a unit primitive or adjust the vertices themselves?

namespace Rapture {

class Primitives {
  public:
    static StaticMesh CreateCube();
    static StaticMesh CreateSphere(float radius, uint32_t segments);

    /**
     * @brief Creates an upright capsule centred on the origin
     * @param radius The radius of the caps and of the cylinder between them
     * @param halfHeight Half the height of the cylinder, the caps come on top of it
     * @param segments How many steps the capsule takes around, an even number
     * @return The mesh
     */
    static StaticMesh CreateCapsule(float radius, float halfHeight, uint32_t segments);
    static StaticMesh CreatePlane(float segments = 1);
    static StaticMesh CreateLine(float start, float end);

  private:
};

} // namespace Rapture

#endif // RAPTURE__MESH_PRIMITIVES_H
