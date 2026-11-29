#include "AssetEditors.h"

#include "ui/GraphVisuals.h"

#include <rapture/assets/asset_manager/AssetManager.h>
#include <rapture/assets/materials/AMaterialInstance.h>
#include <rapture/assets/materials/Material.h>
#include <rapture/assets/materials/MaterialInstance.h>
#include <rapture/assets/meshes/AMesh.h>
#include <rapture/assets/meshes/ASkeletalMesh.h>
#include <rapture/assets/meshes/AStaticMesh.h>
#include <rapture/assets/skeletons/ASkeleton.h>
#include <rapture/assets/textures/ATexture.h>
#include <rapture/core/utils/Log.h>
#include <rapture/scene/instances/Bone3D.h>
#include <rapture/scene/instances/SkeletonPose.h>

#include <cctype>
#include <cstdio>
#include <format>
#include <iterator>
#include <span>
#include <vector>

template <typename T>
static T *s_assetAs(Rapture::AssetHandle handle)
{
    Rapture::AssetRef ref = Rapture::AssetManager::getAsset(handle);
    return ref ? ref->as<T>() : nullptr;
}

/**
 * @brief The mesh an open asset holds, whichever kind of mesh asset it is
 * @param handle The asset to resolve
 * @return The mesh asset, or nullptr if the handle names neither kind
 */
static Rapture::AMesh *s_meshAsset(Rapture::AssetHandle handle)
{
    if (auto *staticMesh = s_assetAs<Rapture::AStaticMesh>(handle)) {
        return staticMesh;
    }
    return s_assetAs<Rapture::ASkeletalMesh>(handle);
}

/**
 * @brief The geometry an open mesh asset holds, whichever kind of mesh asset it is
 * @param handle The asset to resolve
 * @return The geometry, or nullptr if the handle names neither kind
 */
static const Rapture::Mesh *s_meshGeometry(Rapture::AssetHandle handle)
{
    if (auto *staticMesh = s_assetAs<Rapture::AStaticMesh>(handle)) {
        return &staticMesh->geometry();
    }
    if (auto *skeletalMesh = s_assetAs<Rapture::ASkeletalMesh>(handle)) {
        return &skeletalMesh->geometry();
    }
    return nullptr;
}

static constexpr float MESH_BAKE_SCALE_MIN = 0.001f;
static constexpr float MESH_BAKE_SCALE_MAX = 10.0f;

static std::string s_formatCount(uint64_t count)
{
    std::string digits = std::to_string(count);
    std::string grouped;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) {
            grouped += ',';
        }
        grouped += digits[i];
    }
    return grouped;
}

static std::string s_formatExtent(const glm::vec3 &extent)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.2f x %.2f x %.2f m", extent.x, extent.y, extent.z);
    return buffer;
}

void MeshAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        m_triangleCount = rowText(t, "Triangles", "");
        m_vertexCount = rowText(t, "Vertices", "");
        m_bounds = rowText(t, "Bounds", "");
        // TODO: whether the mesh takes part in ray tracing
        rowCheckbox(t, "Ray tracing", &m_rayTraced, [](bool rayTraced) { (void)rayTraced; });
    });
}

void MeshAssetEditor::sync(Rapture::AssetHandle handle)
{
    if (!subjectChanged()) {
        return;
    }

    const Rapture::Mesh *mesh = s_meshGeometry(handle);
    if (mesh == nullptr) {
        return;
    }

    m_triangleCount->setText(s_formatCount(mesh->getIndexCount() / 3));
    m_vertexCount->setText(s_formatCount(mesh->getVertexCount()));
    m_bounds->setText(s_formatExtent(mesh->getBoundsMax() - mesh->getBoundsMin()));
}

void MeshMaterialAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    // the mesh decides how many slots there are, so the rows are built against the open asset
    const Rapture::AMesh *mesh = s_meshAsset(m_handle);
    m_materialPickers.clear();
    m_materialPickers.resize(mesh != nullptr ? mesh->materialSlots().size() : 0);

    fieldTable(ch, [this](Amethyst::TableScope &t) {
        for (uint32_t slot = 0; slot < m_materialPickers.size(); slot++) {
            rowAssetPicker(t, "Slot " + std::to_string(slot), m_materialPickers[slot], {.types = {Rapture::ASSET_MATERIAL_INSTANCE}},
                           [this, slot](Rapture::AssetHandle material) { applyMaterialSlot(slot, material); });
        }
    });
}

void MeshMaterialAssetEditor::applyMaterialSlot(uint32_t slot, Rapture::AssetHandle material)
{
    Rapture::AMesh *mesh = s_meshAsset(m_handle);
    if (mesh == nullptr) {
        return;
    }

    mesh->setMaterialSlot(slot, material);

    const Rapture::AssetMetadata &metadata = Rapture::AssetManager::getAssetMetadata(m_handle);
    if (!Rapture::AssetManager::saveAsset(m_handle, metadata.assetPath.parent_path())) {
        RP_ERROR("could not write '{}' back, its default materials are only set for this run", metadata.getName());
    }
}

void MeshMaterialAssetEditor::sync(Rapture::AssetHandle handle)
{
    const Rapture::AMesh *mesh = s_meshAsset(handle);
    if (mesh == nullptr) {
        return;
    }

    if (mesh->materialSlots().size() != m_materialPickers.size()) {
        if (requestRefresh) {
            requestRefresh();
        }
        return;
    }

    for (uint32_t slot = 0; slot < m_materialPickers.size(); slot++) {
        if (m_materialPickers[slot].has_value()) {
            m_materialPickers[slot]->setAsset(mesh->materialSlot(slot));
        }
    }
}

MeshTransformAssetEditor::MeshTransformAssetEditor(MeshBakeTransform &bakeTransform) : m_bakeTransform(bakeTransform) {}

void MeshTransformAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    std::vector<std::string> upAxisOptions(std::begin(MESH_UP_AXIS_LABELS), std::end(MESH_UP_AXIS_LABELS));

    fieldTable(ch, [this, &upAxisOptions](Amethyst::TableScope &t) {
        rowSlider(
            t, "Scale", &m_bakeTransform.scale, MESH_BAKE_SCALE_MIN, MESH_BAKE_SCALE_MAX,
            [this](float scale) {
                (void)scale;
                if (m_bakeTransform.onChanged != nullptr) {
                    m_bakeTransform.onChanged();
                }
            },
            "%.3f");
        rowDropdown(t, "Up axis", MESH_UP_AXIS_LABELS[m_bakeTransform.upAxis], upAxisOptions, [this](int axis) {
            m_bakeTransform.upAxis = static_cast<MeshUpAxis>(axis);
            if (m_bakeTransform.onChanged != nullptr) {
                m_bakeTransform.onChanged();
            }
        });
    });
}

void MeshImportAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        m_sourcePath = rowText(t, "Source", "");
        m_meshInFile = rowText(t, "Mesh in file", "");
        // TODO: read both from the mesh's import config once mesh imports record one
        rowText(t, "Scale", "1.000");
        rowText(t, "Up axis", MESH_UP_AXIS_LABELS[MESH_UP_AXIS_Y]);
    });
}

void MeshImportAssetEditor::sync(Rapture::AssetHandle handle)
{
    if (!subjectChanged()) {
        return;
    }

    const Rapture::AssetMetadata &metadata = Rapture::AssetManager::getAssetMetadata(handle);
    if (!metadata.provenance.has_value()) {
        m_sourcePath->setText("Generated");
        m_meshInFile->setText("");
        return;
    }

    const Rapture::AssetProvenance &provenance = *metadata.provenance;
    m_sourcePath->setText(provenance.sourcePath.generic_string());
    m_meshInFile->setText(provenance.sourceSubIndex.has_value() ? std::to_string(*provenance.sourceSubIndex) : "");
}

void MeshSkeletonAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        m_skeletonName = rowText(t, "Bound To", "");
        m_jointCount = rowText(t, "Joints", "0");
    });
}

void MeshSkeletonAssetEditor::sync(Rapture::AssetHandle handle)
{
    const Rapture::ASkeletalMesh *mesh = s_assetAs<Rapture::ASkeletalMesh>(handle);
    if (mesh == nullptr) {
        return;
    }

    if (m_skeletonName != nullptr) {
        m_skeletonName->setText(Rapture::AssetManager::getAssetMetadata(mesh->skeleton()).getName());
    }
    if (m_jointCount != nullptr) {
        m_jointCount->setText(std::to_string(mesh->geometry().getJointCount()));
    }
}

// A mesh names the skeleton it is bound to only once it is loaded, so offering the meshes that fit a
// skeleton means loading each candidate. Filtering without loading needs the binding on the metadata.
static bool s_meshUsesSkeleton(Rapture::AssetHandle mesh, Rapture::AssetHandle skeleton)
{
    const Rapture::ASkeletalMesh *asset = s_assetAs<Rapture::ASkeletalMesh>(mesh);
    return asset != nullptr && asset->skeleton() == skeleton;
}

static AssetPickerConfig s_previewMeshPickerConfig(Rapture::AssetHandle skeleton)
{
    return AssetPickerConfig{
        .types = {Rapture::ASSET_SKELETAL_MESH},
        .predicate =
            [skeleton](Rapture::AssetHandle mesh, const Rapture::AssetMetadata &metadata) {
                (void)metadata;
                return s_meshUsesSkeleton(mesh, skeleton);
            },
        .allowsEmpty = true,
    };
}

void SkeletonPreviewAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    // the skeleton decides how many rows there are, so they are built against the open asset
    const Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(m_handle);
    m_meshPickers.clear();
    m_meshPickers.resize(asset != nullptr ? asset->previewMeshes().size() : 0);

    fieldTable(ch, [this](Amethyst::TableScope &t) {
        for (uint32_t index = 0; index < m_meshPickers.size(); index++) {
            rowAssetPicker(t, "Mesh " + std::to_string(index), m_meshPickers[index], s_previewMeshPickerConfig(m_handle),
                           [this, index](Rapture::AssetHandle mesh) {
                               if (mesh == Rapture::INVALID_ASSET_HANDLE) {
                                   removePreviewMesh(index);
                               } else {
                                   replacePreviewMesh(index, mesh);
                               }
                           });
        }
        rowAssetPicker(t, "Mesh " + std::to_string(m_meshPickers.size()), m_addMeshPicker, s_previewMeshPickerConfig(m_handle),
                       [this](Rapture::AssetHandle mesh) { addPreviewMesh(mesh); });
    });
}

void SkeletonPreviewAssetEditor::replacePreviewMesh(uint32_t index, Rapture::AssetHandle mesh)
{
    Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(m_handle);
    if (asset == nullptr || index >= asset->previewMeshes().size()) {
        return;
    }

    std::vector<Rapture::AssetHandle> meshes(asset->previewMeshes().begin(), asset->previewMeshes().end());
    std::vector<Rapture::AssetHandle> shown = meshes;
    meshes[index] = mesh;

    for (Rapture::AssetHandle previous : shown) {
        asset->removePreviewMesh(previous);
    }
    for (Rapture::AssetHandle kept : meshes) {
        asset->addPreviewMesh(kept);
    }

    savePreviewMeshes();
}

void SkeletonPreviewAssetEditor::removePreviewMesh(uint32_t index)
{
    Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(m_handle);
    if (asset == nullptr || index >= asset->previewMeshes().size()) {
        return;
    }

    if (asset->removePreviewMesh(asset->previewMeshes()[index])) {
        savePreviewMeshes();
    }
}

void SkeletonPreviewAssetEditor::addPreviewMesh(Rapture::AssetHandle mesh)
{
    Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(m_handle);
    if (asset == nullptr) {
        return;
    }

    if (asset->addPreviewMesh(mesh)) {
        savePreviewMeshes();
    }
}

void SkeletonPreviewAssetEditor::savePreviewMeshes()
{
    const Rapture::AssetMetadata &metadata = Rapture::AssetManager::getAssetMetadata(m_handle);
    if (!Rapture::AssetManager::saveAsset(m_handle, metadata.assetPath.parent_path())) {
        RP_ERROR("could not write '{}' back, its preview meshes are only set for this run", metadata.getName());
    }
}

void SkeletonPreviewAssetEditor::sync(Rapture::AssetHandle handle)
{
    const Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(handle);
    if (asset == nullptr) {
        return;
    }

    std::span<const Rapture::AssetHandle> shown = asset->previewMeshes();
    if (shown.size() != m_meshPickers.size()) {
        if (requestRefresh) {
            requestRefresh();
        }
        return;
    }

    for (uint32_t index = 0; index < m_meshPickers.size(); index++) {
        if (m_meshPickers[index].has_value()) {
            m_meshPickers[index]->setAsset(shown[index]);
        }
    }
    if (m_addMeshPicker.has_value()) {
        m_addMeshPicker->setAsset(Rapture::INVALID_ASSET_HANDLE);
    }
}

void SkeletonAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        m_jointCount = rowText(t, "Joints", "0");
        m_rootCount = rowText(t, "Roots", "0");
    });
}

void SkeletonAssetEditor::sync(Rapture::AssetHandle handle)
{
    const Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(handle);
    if (asset == nullptr) {
        return;
    }

    const Rapture::Skeleton &skeleton = asset->skeleton();

    uint32_t roots = 0;
    for (Rapture::Skeleton::JointIndex parent : skeleton.getParents()) {
        if (parent == Rapture::Skeleton::INVALID_JOINT_INDEX) {
            ++roots;
        }
    }

    if (m_jointCount != nullptr) {
        m_jointCount->setText(std::to_string(skeleton.getJointCount()));
    }
    if (m_rootCount != nullptr) {
        m_rootCount->setText(std::to_string(roots));
    }
}

static constexpr double JOINT_TRANSLATION_LIMIT = 100000.0;
static constexpr double JOINT_SCALE_LIMIT = 1000.0;

void SkeletonJointAssetEditor::setBone(Rapture::Bone3D *bone)
{
    m_subjectChanged = m_subjectChanged || bone != m_bone;
    m_bone = bone;
    m_jointName = bone != nullptr ? std::string(bone->name()) : std::string();
}

void SkeletonJointAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        // TODO: pick the parent here once a pose rebuilds its bones when its skeleton's hierarchy changes
        m_parentName = rowText(t, "Parent", "");
        rowAxesVec3(t, "Translation", m_values[0], 0.01, -JOINT_TRANSLATION_LIMIT, JOINT_TRANSLATION_LIMIT,
                    [this]() { applyRestTransform(); });
        rowAxesVec3(t, "Rotation", m_values[1], 0.5, -360.0, 360.0, [this]() { applyRestTransform(); });
        rowAxesVec3(t, "Scale", m_values[2], 0.01, -JOINT_SCALE_LIMIT, JOINT_SCALE_LIMIT, [this]() { applyRestTransform(); });
    });
}

void SkeletonJointAssetEditor::applyRestTransform()
{
    Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(m_handle);
    if (asset == nullptr || m_bone == nullptr) {
        return;
    }

    const glm::vec3 euler(static_cast<float>(m_values[1][0]), static_cast<float>(m_values[1][1]), static_cast<float>(m_values[1][2]));

    Rapture::Skeleton::JointTransform rest;
    rest.position = glm::vec3(static_cast<float>(m_values[0][0]), static_cast<float>(m_values[0][1]), static_cast<float>(m_values[0][2]));
    rest.rotation = glm::quat(glm::radians(euler));
    rest.scale = glm::vec3(static_cast<float>(m_values[2][0]), static_cast<float>(m_values[2][1]), static_cast<float>(m_values[2][2]));
    m_shownRotation = rest.rotation;

    const Rapture::Skeleton::JointIndex joint = m_bone->getJoint();
    asset->skeleton().setRestTransform(joint, rest);
    if (m_bone->getPose() != nullptr) {
        m_bone->getPose()->setJointLocal(joint, rest);
    }
}

void SkeletonJointAssetEditor::sync(Rapture::AssetHandle handle)
{
    const Rapture::ASkeleton *asset = s_assetAs<Rapture::ASkeleton>(handle);
    if (asset == nullptr || m_bone == nullptr || m_bone->getJoint() == Rapture::Skeleton::INVALID_JOINT_INDEX) {
        return;
    }

    const Rapture::Skeleton &skeleton = asset->skeleton();
    const Rapture::Skeleton::JointIndex joint = m_bone->getJoint();
    const Rapture::Skeleton::JointTransform &rest = skeleton.getRestPose().joints[joint];

    if (subjectChanged() && m_parentName != nullptr) {
        const Rapture::Skeleton::JointIndex parent = skeleton.getParent(joint);
        m_parentName->setText(parent == Rapture::Skeleton::INVALID_JOINT_INDEX ? "None" : skeleton.getNames()[parent]);
    }

    for (int axis = 0; axis < 3; ++axis) {
        m_values[0][axis] = rest.position[axis];
        m_values[2][axis] = rest.scale[axis];
    }

    // the angles are only read back when the rotation changed elsewhere, so the ones typed in are not rewritten
    if (subjectChanged() || rest.rotation != m_shownRotation) {
        const glm::vec3 euler = glm::degrees(glm::eulerAngles(rest.rotation));
        for (int axis = 0; axis < 3; ++axis) {
            m_values[1][axis] = euler[axis];
        }
        m_shownRotation = rest.rotation;
    }
}

static std::string_view s_textureFormatName(Rapture::TextureFormat format)
{
    switch (format) {
    case Rapture::TextureFormat::RGBA8:
        return "RGBA8";
    case Rapture::TextureFormat::RGB8:
        return "RGB8";
    case Rapture::TextureFormat::BGRA8:
        return "BGRA8";
    case Rapture::TextureFormat::RGBA16F:
        return "RGBA16F";
    case Rapture::TextureFormat::RGB16F:
        return "RGB16F";
    case Rapture::TextureFormat::RGBA32F:
        return "RGBA32F";
    case Rapture::TextureFormat::RGB32F:
        return "RGB32F";
    case Rapture::TextureFormat::R11G11B10F:
        return "R11G11B10F";
    case Rapture::TextureFormat::RG16F:
        return "RG16F";
    case Rapture::TextureFormat::R16F:
        return "R16F";
    case Rapture::TextureFormat::R16:
        return "R16";
    case Rapture::TextureFormat::R32F:
        return "R32F";
    case Rapture::TextureFormat::R32UI:
        return "R32UI";
    case Rapture::TextureFormat::R8UI:
        return "R8UI";
    case Rapture::TextureFormat::R8U:
        return "R8U";
    case Rapture::TextureFormat::BC1_RGB:
        return "BC1 RGB";
    case Rapture::TextureFormat::BC1_RGBA:
        return "BC1 RGBA";
    case Rapture::TextureFormat::BC3:
        return "BC3";
    case Rapture::TextureFormat::BC4:
        return "BC4";
    case Rapture::TextureFormat::BC5:
        return "BC5";
    case Rapture::TextureFormat::BC7:
        return "BC7";
    case Rapture::TextureFormat::BC6H:
        return "BC6H";
    case Rapture::TextureFormat::D32F:
        return "D32F";
    case Rapture::TextureFormat::D24S8:
        return "D24S8";
    }
    return "Unknown";
}

static std::string s_formatTextureFormat(const Rapture::TextureSpecification &spec)
{
    std::string name(s_textureFormatName(spec.format));
    const bool hasSrgbForm = Rapture::toVkFormat(spec.format, true) != Rapture::toVkFormat(spec.format, false);
    if (spec.srgb && hasSrgbForm) {
        name += ", sRGB";
    }
    return name;
}

static std::string s_formatMegabytes(uint64_t bytes)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return buffer;
}

void TextureAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    fieldTable(ch, [this](Amethyst::TableScope &t) {
        m_resolution = rowText(t, "Resolution", "");
        m_format = rowText(t, "Format", "");
        m_mipCount = rowText(t, "Mips", "");
        m_gpuMemory = rowText(t, "GPU memory", "");
    });
}

void TextureAssetEditor::sync(Rapture::AssetHandle handle)
{
    if (!subjectChanged()) {
        return;
    }

    auto *texture = s_assetAs<Rapture::ATexture>(handle);
    if (texture == nullptr) {
        return;
    }

    const Rapture::TextureSpecification &spec = texture->texture().getSpecification();
    if (m_resolution != nullptr) {
        m_resolution->setText(std::to_string(spec.width) + " x " + std::to_string(spec.height));
    }
    if (m_format != nullptr) {
        m_format->setText(s_formatTextureFormat(spec));
    }
    if (m_mipCount != nullptr) {
        m_mipCount->setText(std::to_string(spec.mipLevels));
    }
    if (m_gpuMemory != nullptr) {
        m_gpuMemory->setText(s_formatMegabytes(texture->texture().getSizeBytes()));
    }
}

static Rapture::MaterialInstance *s_materialInstance(Rapture::AssetHandle handle)
{
    auto *asset = s_assetAs<Rapture::AMaterialInstance>(handle);
    return asset != nullptr ? &asset->material() : nullptr;
}

static std::string s_parameterLabel(std::string_view id)
{
    std::string label(id);
    bool wordStart = true;
    for (char &c : label) {
        if (c == '_') {
            c = ' ';
            wordStart = true;
            continue;
        }
        if (wordStart) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        wordStart = false;
    }
    return label;
}

static void s_readParameterValues(const Rapture::MaterialInstance &instance, const Rapture::ParameterId &id, Rapture::PinType type,
                                  std::array<float, 4> &values)
{
    switch (type) {
    case Rapture::PinType::FLOAT:
        values[0] = instance.getParameter<float>(id);
        break;
    case Rapture::PinType::INT:
        values[0] = static_cast<float>(instance.getParameter<int32_t>(id));
        break;
    case Rapture::PinType::VEC2: {
        const glm::vec2 v = instance.getParameter<glm::vec2>(id);
        values = {v.x, v.y, 0.0f, 0.0f};
        break;
    }
    case Rapture::PinType::VEC3: {
        const glm::vec3 v = instance.getParameter<glm::vec3>(id);
        values = {v.x, v.y, v.z, 0.0f};
        break;
    }
    case Rapture::PinType::VEC4: {
        const glm::vec4 v = instance.getParameter<glm::vec4>(id);
        values = {v.x, v.y, v.z, v.w};
        break;
    }
    case Rapture::PinType::TEXTURE:
        break;
    }
}

static void s_writeParameterValues(Rapture::MaterialInstance &instance, const Rapture::ParameterId &id, Rapture::PinType type,
                                   const std::array<float, 4> &values)
{
    switch (type) {
    case Rapture::PinType::FLOAT:
        instance.setParameter(id, values[0]);
        break;
    case Rapture::PinType::INT:
        instance.setParameter(id, static_cast<int32_t>(values[0]));
        break;
    case Rapture::PinType::VEC2:
        instance.setParameter(id, glm::vec2(values[0], values[1]));
        break;
    case Rapture::PinType::VEC3:
        instance.setParameter(id, glm::vec3(values[0], values[1], values[2]));
        break;
    case Rapture::PinType::VEC4:
        instance.setParameter(id, glm::vec4(values[0], values[1], values[2], values[3]));
        break;
    case Rapture::PinType::TEXTURE:
        break;
    }
}

static std::string s_formatParameterValue(const Rapture::MaterialInstance &instance, const Rapture::ParameterId &id, Rapture::PinType type)
{
    if (type == Rapture::PinType::TEXTURE) {
        const Rapture::AssetHandle texture = instance.getParameter<Rapture::AssetHandle>(id);
        return texture == Rapture::INVALID_ASSET_HANDLE ? std::string("None") : Rapture::AssetManager::getAssetMetadata(texture).getName();
    }

    std::array<float, 4> values = {};
    s_readParameterValues(instance, id, type, values);
    std::string text;
    for (uint32_t i = 0; i < Rapture::Graph_pinTypeComponents(type); ++i) {
        if (i > 0) {
            text += ", ";
        }
        text += type == Rapture::PinType::INT ? std::to_string(static_cast<int32_t>(values[i])) : std::format("{:.3f}", values[i]);
    }
    return text;
}

void MaterialInstanceAssetEditor::setSubject(Rapture::AssetHandle handle)
{
    AssetEditorBase::setSubject(handle);
    m_title = Rapture::AssetManager::getAssetMetadata(handle).getName();
}

void MaterialInstanceAssetEditor::buildBody(Amethyst::CollapsibleHeaderScope &ch)
{
    m_rows.clear();
    Rapture::MaterialInstance *instance = s_materialInstance(m_handle);
    const Rapture::BaseMaterial *base = instance != nullptr ? instance->getBaseMaterial() : nullptr;
    const bool readOnly = Rapture::AssetManager::getAssetMetadata(m_handle).readOnly;

    if (base != nullptr) {
        m_rows.reserve(base->getCompiledParameters().size());
        for (const Rapture::CompiledParameter &parameter : base->getCompiledParameters()) {
            m_rows.push_back({.id = parameter.name,
                              .type = parameter.type,
                              .locked = parameter.locked,
                              .overridden = instance->isParameterOverridden(parameter.name),
                              .min = parameter.min,
                              .max = parameter.max});
        }
    }

    fieldTableWithResetColumn(ch, [&](Amethyst::TableScope &t) {
        rowAssetPicker(t, "Base material", m_baseMaterialPicker, AssetPickerConfig{.types = {Rapture::ASSET_MATERIAL}, .locked = true}, {});
        m_baseMaterialPicker->setAsset(instance != nullptr ? instance->getBaseMaterialHandle() : Rapture::INVALID_ASSET_HANDLE);
        for (size_t i = 0; i < m_rows.size(); ++i) {
            buildParameterRow(t, *instance, i, readOnly);
        }
    });
}

void MaterialInstanceAssetEditor::buildParameterRow(Amethyst::TableScope &t, Rapture::MaterialInstance &instance, size_t rowIndex,
                                                    bool readOnly)
{
    ParameterRow &row = m_rows[rowIndex];
    const std::string label = s_parameterLabel(row.id);

    if (readOnly || row.locked) {
        rowText(t, label, s_formatParameterValue(instance, row.id, row.type));
        return;
    }

    std::function<void()> onReset;
    if (row.overridden) {
        onReset = [this, rowIndex]() {
            if (Rapture::MaterialInstance *edited = s_materialInstance(m_handle)) {
                edited->resetParameter(m_rows[rowIndex].id);
            }
            requestRefresh();
        };
    }

    if (row.type == Rapture::PinType::TEXTURE) {
        rowAssetPicker(
            t, label, row.texturePicker, AssetPickerConfig{.types = {Rapture::ASSET_TEXTURE}},
            [this, rowIndex](Rapture::AssetHandle texture) {
                if (Rapture::MaterialInstance *edited = s_materialInstance(m_handle)) {
                    edited->setParameter(m_rows[rowIndex].id, texture);
                }
                if (!m_rows[rowIndex].overridden) {
                    requestRefresh();
                }
            },
            onReset);
        row.shownTexture = instance.getParameter<Rapture::AssetHandle>(row.id);
        row.texturePicker->setAsset(row.shownTexture);
        return;
    }

    s_readParameterValues(instance, row.id, row.type, row.values);
    const auto writeValues = [this, rowIndex]() {
        const ParameterRow &edited = m_rows[rowIndex];
        if (Rapture::MaterialInstance *material = s_materialInstance(m_handle)) {
            s_writeParameterValues(*material, edited.id, edited.type, edited.values);
        }
        if (!edited.overridden) {
            requestRefresh();
        }
    };

    if (row.type == Rapture::PinType::FLOAT && row.min.has_value() && row.max.has_value()) {
        rowSlider(t, label, &row.values[0], row.min->f, row.max->f, [writeValues](float) { writeValues(); }, "%.3f", onReset);
        return;
    }
    const std::span<float> values(row.values.data(), Rapture::Graph_pinTypeComponents(row.type));
    rowFloatFields(t, label, values, row.type == Rapture::PinType::INT, writeValues, onReset, PinType_fieldBounds(row.type, row.min, row.max));
}

static bool s_sameBound(const std::optional<Rapture::PinValue> &a, const std::optional<Rapture::PinValue> &b, Rapture::PinType type)
{
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a.has_value() || Rapture::Graph_pinValuesEqual(*a, *b, type);
}

bool MaterialInstanceAssetEditor::rowsMatchInstance(const Rapture::MaterialInstance &instance) const
{
    const Rapture::BaseMaterial *base = instance.getBaseMaterial();
    if (base == nullptr) {
        return m_rows.empty();
    }

    const std::vector<Rapture::CompiledParameter> &parameters = base->getCompiledParameters();
    if (parameters.size() != m_rows.size()) {
        return false;
    }
    for (size_t i = 0; i < parameters.size(); ++i) {
        const ParameterRow &row = m_rows[i];
        if (parameters[i].name != row.id || parameters[i].type != row.type || parameters[i].locked != row.locked ||
            !s_sameBound(parameters[i].min, row.min, row.type) || !s_sameBound(parameters[i].max, row.max, row.type) ||
            instance.isParameterOverridden(row.id) != row.overridden) {
            return false;
        }
    }
    return true;
}

void MaterialInstanceAssetEditor::sync(Rapture::AssetHandle handle)
{
    Rapture::MaterialInstance *instance = s_materialInstance(handle);
    if (instance == nullptr) {
        return;
    }
    if (!rowsMatchInstance(*instance)) {
        requestRefresh();
        return;
    }

    for (ParameterRow &row : m_rows) {
        if (row.type != Rapture::PinType::TEXTURE) {
            s_readParameterValues(*instance, row.id, row.type, row.values);
            continue;
        }
        const Rapture::AssetHandle texture = instance->getParameter<Rapture::AssetHandle>(row.id);
        if (row.texturePicker.has_value() && texture != row.shownTexture) {
            row.shownTexture = texture;
            row.texturePicker->setAsset(texture);
        }
    }
}
