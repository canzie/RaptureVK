#include "assets/meshes/MeshPrimitives.h"
#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace Rapture {

StaticMesh Primitives::CreateCube()
{
    MeshAllocatorParams params;

    // Setup buffer layout for cube (position, normal, UV)
    BufferLayout bufferLayout;
    BufferAttribute positionAttribute;
    positionAttribute.name = BufferAttributeID::POSITION;
    positionAttribute.componentType = FLOAT_TYPE;
    positionAttribute.type = BufferAttributeType::VEC3;
    positionAttribute.offset = 0;
    bufferLayout.buffer_attribs.push_back(positionAttribute);

    BufferAttribute normalAttribute;
    normalAttribute.name = BufferAttributeID::NORMAL;
    normalAttribute.componentType = FLOAT_TYPE;
    normalAttribute.type = BufferAttributeType::VEC3;
    normalAttribute.offset = 12;
    bufferLayout.buffer_attribs.push_back(normalAttribute);

    BufferAttribute uvAttribute;
    uvAttribute.name = BufferAttributeID::TEXCOORD_0;
    uvAttribute.componentType = FLOAT_TYPE;
    uvAttribute.type = BufferAttributeType::VEC2;
    uvAttribute.offset = 24;
    bufferLayout.buffer_attribs.push_back(uvAttribute);

    bufferLayout.calculateVertexSize();
    params.bufferLayout = bufferLayout;
    params.boundsMin = glm::vec3(-0.5f);
    params.boundsMax = glm::vec3(0.5f);

    // Cube vertices (24 vertices, 4 per face for proper normals and UVs)
    // Format: position (3 floats), normal (3 floats), UV (2 floats)
    std::vector<float> vertices = {
        // Front face
        -0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, // Bottom-left
        0.5f, -0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f,  // Bottom-right
        0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f,   // Top-right
        -0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f,  // Top-left

        // Back face
        0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f,  // Bottom-left
        -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f, // Bottom-right
        -0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f,  // Top-right
        0.5f, 0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f,   // Top-left

        // Left face
        -0.5f, -0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, // Bottom-left
        -0.5f, -0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f,  // Bottom-right
        -0.5f, 0.5f, 0.5f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f,   // Top-right
        -0.5f, 0.5f, -0.5f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f,  // Top-left

        // Right face
        0.5f, -0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,  // Bottom-left
        0.5f, -0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, // Bottom-right
        0.5f, 0.5f, -0.5f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f,  // Top-right
        0.5f, 0.5f, 0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,   // Top-left

        // Top face
        -0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,  // Bottom-left
        0.5f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f,   // Bottom-right
        0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f,  // Top-right
        -0.5f, 0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, // Top-left

        // Bottom face
        -0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, // Bottom-left
        0.5f, -0.5f, -0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f,  // Bottom-right
        0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f,   // Top-right
        -0.5f, -0.5f, 0.5f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f   // Top-left
    };

    std::vector<uint16_t> indices = {// Front face
                                     0, 1, 2, 2, 3, 0,
                                     // Back face
                                     4, 5, 6, 6, 7, 4,
                                     // Left face
                                     8, 9, 10, 10, 11, 8,
                                     // Right face
                                     12, 13, 14, 14, 15, 12,
                                     // Top face
                                     16, 17, 18, 18, 19, 16,
                                     // Bottom face
                                     20, 21, 22, 22, 23, 20};

    params.vertexData = vertices.data();
    params.vertexDataSize = vertices.size() * sizeof(float);
    params.indexData = indices.data();
    params.indexDataSize = indices.size() * sizeof(uint16_t);
    params.indexCount = indices.size();
    params.indexType = VK_INDEX_TYPE_UINT16;

    return StaticMesh(params);
}

/**
 * @brief One horizontal ring of a round mesh
 */
struct MeshRing {
    float theta;
    float centerY;
    float v;
};

/**
 * @brief Builds a closed round mesh out of rings, from the top one down
 * @param rings The rings, each the same number of vertices around
 * @param radius The radius of the sphere every ring lies on
 * @param boundsHalfHeight Half the height of the whole mesh
 * @param segments How many steps each ring takes around
 * @return The mesh
 */
static StaticMesh s_createFromRings(const std::vector<MeshRing> &rings, float radius, float boundsHalfHeight, uint32_t segments)
{
    MeshAllocatorParams params;

    // Setup buffer layout (position, normal, UV)
    BufferLayout bufferLayout;
    BufferAttribute positionAttribute;
    positionAttribute.name = BufferAttributeID::POSITION;
    positionAttribute.componentType = FLOAT_TYPE;
    positionAttribute.type = BufferAttributeType::VEC3;
    positionAttribute.offset = 0;
    bufferLayout.buffer_attribs.push_back(positionAttribute);

    BufferAttribute normalAttribute;
    normalAttribute.name = BufferAttributeID::NORMAL;
    normalAttribute.componentType = FLOAT_TYPE;
    normalAttribute.type = BufferAttributeType::VEC3;
    normalAttribute.offset = 12;
    bufferLayout.buffer_attribs.push_back(normalAttribute);

    BufferAttribute uvAttribute;
    uvAttribute.name = BufferAttributeID::TEXCOORD_0;
    uvAttribute.componentType = FLOAT_TYPE;
    uvAttribute.type = BufferAttributeType::VEC2;
    uvAttribute.offset = 24;
    bufferLayout.buffer_attribs.push_back(uvAttribute);

    bufferLayout.calculateVertexSize();
    params.bufferLayout = bufferLayout;
    params.boundsMin = glm::vec3(-radius, -boundsHalfHeight, -radius);
    params.boundsMax = glm::vec3(radius, boundsHalfHeight, radius);

    std::vector<float> vertices;
    std::vector<uint16_t> indices;

    // Generate vertices using spherical coordinates
    for (const MeshRing &ring : rings) {
        float sinTheta = sin(ring.theta);
        float cosTheta = cos(ring.theta);

        for (uint32_t lon = 0; lon <= segments; ++lon) {
            float phi = lon * 2 * M_PI / segments; // Longitude angle
            float sinPhi = sin(phi);
            float cosPhi = cos(phi);

            // Position
            float x = radius * sinTheta * cosPhi;
            float y = ring.centerY + radius * cosTheta;
            float z = radius * sinTheta * sinPhi;

            // Normal (normalized position for unit sphere)
            float nx = sinTheta * cosPhi;
            float ny = cosTheta;
            float nz = sinTheta * sinPhi;

            // UV coordinates
            float u = (float)lon / segments;
            float v = ring.v;

            vertices.insert(vertices.end(), {x, y, z, nx, ny, nz, u, v});
        }
    }

    // Generate indices with correct winding order (counter-clockwise)
    for (uint16_t lat = 0; lat + 1u < rings.size(); ++lat) {
        for (uint16_t lon = 0; lon < segments; ++lon) {
            uint16_t first = lat * (segments + 1) + lon;
            uint16_t second = first + segments + 1;

            // First triangle (counter-clockwise)
            indices.push_back(first);
            indices.push_back(first + 1);
            indices.push_back(second);

            // Second triangle (counter-clockwise)
            indices.push_back(second);
            indices.push_back(first + 1);
            indices.push_back(second + 1);
        }
    }

    params.vertexData = vertices.data();
    params.vertexDataSize = vertices.size() * sizeof(float);
    params.indexData = indices.data();
    params.indexDataSize = indices.size() * sizeof(uint16_t);
    params.indexCount = indices.size();
    params.indexType = VK_INDEX_TYPE_UINT16;

    return StaticMesh(params);
}

StaticMesh Primitives::CreateSphere(float radius, uint32_t segments)
{
    std::vector<MeshRing> rings;
    for (uint32_t lat = 0; lat <= segments; ++lat) {
        rings.push_back({static_cast<float>(lat * M_PI / segments), 0.0f, static_cast<float>(lat) / segments});
    }

    return s_createFromRings(rings, radius, radius, segments);
}

StaticMesh Primitives::CreateCapsule(float radius, float halfHeight, uint32_t segments)
{
    const float capLength = static_cast<float>(M_PI) * 0.5f * radius;
    const float profileLength = 2.0f * (capLength + halfHeight);
    const uint32_t equator = segments / 2;

    // the equator is there twice, once at the bottom of each cap, and the cylinder is what spans the two
    std::vector<MeshRing> rings;
    for (uint32_t lat = 0; lat <= equator; ++lat) {
        float theta = static_cast<float>(lat * M_PI / segments);
        rings.push_back({theta, halfHeight, radius * theta / profileLength});
    }
    for (uint32_t lat = equator; lat <= segments; ++lat) {
        float theta = static_cast<float>(lat * M_PI / segments);
        rings.push_back({theta, -halfHeight, (radius * theta + 2.0f * halfHeight) / profileLength});
    }

    return s_createFromRings(rings, radius, halfHeight + radius, segments);
}

StaticMesh Primitives::CreatePlane(float segments)
{
    MeshAllocatorParams params;

    // Setup buffer layout for plane (position, normal, UV)
    BufferLayout bufferLayout;
    BufferAttribute positionAttribute;
    positionAttribute.name = BufferAttributeID::POSITION;
    positionAttribute.componentType = FLOAT_TYPE;
    positionAttribute.type = BufferAttributeType::VEC3;
    positionAttribute.offset = 0;
    bufferLayout.buffer_attribs.push_back(positionAttribute);

    BufferAttribute normalAttribute;
    normalAttribute.name = BufferAttributeID::NORMAL;
    normalAttribute.componentType = FLOAT_TYPE;
    normalAttribute.type = BufferAttributeType::VEC3;
    normalAttribute.offset = 12;
    bufferLayout.buffer_attribs.push_back(normalAttribute);

    BufferAttribute uvAttribute;
    uvAttribute.name = BufferAttributeID::TEXCOORD_0;
    uvAttribute.componentType = FLOAT_TYPE;
    uvAttribute.type = BufferAttributeType::VEC2;
    uvAttribute.offset = 24;
    bufferLayout.buffer_attribs.push_back(uvAttribute);

    bufferLayout.calculateVertexSize();
    params.bufferLayout = bufferLayout;
    params.boundsMin = glm::vec3(-0.5f, 0.0f, -0.5f);
    params.boundsMax = glm::vec3(0.5f, 0.0f, 0.5f);

    std::vector<float> vertices;
    std::vector<uint16_t> indices;

    // Generate plane vertices
    uint32_t segs = static_cast<uint32_t>(segments);
    for (uint32_t i = 0; i <= segs; ++i) {
        for (uint32_t j = 0; j <= segs; ++j) {
            float x = (float)j / segs - 0.5f; // -0.5 to 0.5
            float z = (float)i / segs - 0.5f; // -0.5 to 0.5
            float y = 0.0f;

            // Normal pointing up
            float nx = 0.0f, ny = 1.0f, nz = 0.0f;

            // UV coordinates
            float u = (float)j / segs;
            float v = (float)i / segs;

            vertices.insert(vertices.end(), {x, y, z, nx, ny, nz, u, v});
        }
    }

    // Wound so the triangle normal comes out along +Y, matching the vertex normal above
    for (uint16_t i = 0; i < segs; ++i) {
        for (uint16_t j = 0; j < segs; ++j) {
            uint16_t first = i * (segs + 1) + j;
            uint16_t second = first + segs + 1;

            indices.push_back(first);
            indices.push_back(second);
            indices.push_back(first + 1);

            indices.push_back(second);
            indices.push_back(second + 1);
            indices.push_back(first + 1);
        }
    }

    params.vertexData = vertices.data();
    params.vertexDataSize = vertices.size() * sizeof(float);
    params.indexData = indices.data();
    params.indexDataSize = indices.size() * sizeof(uint16_t);
    params.indexCount = indices.size();
    params.indexType = VK_INDEX_TYPE_UINT16;

    return StaticMesh(params);
}

StaticMesh Primitives::CreateLine(float start, float end)
{
    MeshAllocatorParams params;

    // Setup buffer layout for line (only position needed)
    BufferLayout bufferLayout;
    BufferAttribute positionAttribute;
    positionAttribute.name = BufferAttributeID::POSITION;
    positionAttribute.componentType = FLOAT_TYPE;
    positionAttribute.type = BufferAttributeType::VEC3;
    positionAttribute.offset = 0;
    bufferLayout.buffer_attribs.push_back(positionAttribute);

    bufferLayout.calculateVertexSize();
    params.bufferLayout = bufferLayout;
    params.boundsMin = glm::vec3(std::min(start, end), 0.0f, 0.0f);
    params.boundsMax = glm::vec3(std::max(start, end), 0.0f, 0.0f);

    // Simple line along X-axis from start to end
    std::vector<float> vertices = {
        start, 0.0f, 0.0f, // Start point
        end,   0.0f, 0.0f  // End point
    };

    std::vector<uint16_t> indices = {
        0, 1 // Line indices
    };

    params.vertexData = vertices.data();
    params.vertexDataSize = vertices.size() * sizeof(float);
    params.indexData = indices.data();
    params.indexDataSize = indices.size() * sizeof(uint16_t);
    params.indexCount = indices.size();
    params.indexType = VK_INDEX_TYPE_UINT16;

    return StaticMesh(params);
}

} // namespace Rapture
