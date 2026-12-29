#ifndef RAPTURE__SCENE_H
#define RAPTURE__SCENE_H

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <rapture/assets/asset_manager/AssetCommon.h>
#include <rapture/core/ecs/entity_accessor.h>
#include <rapture/core/events/EventSignal.h>
#include <rapture/core/serialization/SerialDocument.h>
#include <rapture/core/utils/FreeList.h>
#include <rapture/gpu/acceleration_structures/TLAS.h>
#include <rapture/physics/Common.h>
#include <rapture/scene/EntityCommon.h>
#include <rapture/scene/TickPhase.h>
#include <rapture/scene/components/ChangeChannels.h>
#include <rapture/scene/instances/Instance.h>
#include <span>
#include <string>
#include <vector>

namespace Rapture {

class Camera3D;
class Controller;
class DynamicDiffuseGI;
class RtInstanceData;
struct Counter;
class Environment;
class Instance;
class SceneComponent;
class SceneObject;
class SceneRenderData;
class PhysicsSystem;
struct RenderContext;

namespace scripting {
class LuaRuntime;
}

static constexpr uint32_t SCENE_FORMAT_VERSION = 1;

struct SceneSettings {
    std::string sceneName;
    bool frustumCullingEnabled = true;
};

class Scene {
  public:
    Scene(const std::string &sceneName = "Untitled Scene");
    ~Scene();

    ecs::EntityAccessor createEntity(const std::string &name = "Untitled Entity");
    ecs::EntityAccessor createCube(const std::string &name = "Untitled Entity", Mobility mobility = MOBILITY_STATIC);
    ecs::EntityAccessor createSphere(const std::string &name = "Untitled Entity", Mobility mobility = MOBILITY_STATIC);

    /**
     * @brief Fills a newly created scene with a sun, a sky and a floor
     */
    void addDefaultContent();

    void destroyEntity(ecs::Entity entity);

    void onUpdate(float dt);

    /**
     * @brief Plays this scene for one frame, updating its instances and moving its physics bodies
     * @param dt Seconds since the last frame
     */
    void simulate(float dt);

    ecs::Registry &getRegistry() { return m_registry; }
    const ecs::Registry &getRegistry() const { return m_registry; }

    /**
     * @brief Binds an entity of this scene to the registry that resolves it
     * @param entity The entity to wrap
     * @return An accessor, invalid if the entity is not alive in this scene
     */
    ecs::EntityAccessor accessor(ecs::Entity entity) { return ecs::EntityAccessor(entity, &m_registry); }

    SceneSettings &getSettings();
    const SceneSettings &getSettings() const;

    std::string getSceneName() const;

    /**
     * @brief The controller currently driving this scene, whose camera scene wide work is done from
     * @return The controller, or nullptr if nothing is driving the scene
     */
    Controller *activeController() const { return m_activeController; }
    void setActiveController(Controller *controller) { m_activeController = controller; }

    /**
     * @brief The scene's environment, owner of skybox generation and image-based lighting
     * @return The environment, or nullptr if the scene has none
     */
    Environment *environment() const { return m_environment; }

    /**
     * @brief The scene's rigid body physics simulation.
     */
    PhysicsSystem *physicsSystem() const { return m_physics.get(); }

    /**
     * @brief The hidden root every authored instance lives under
     * @return The root, which is never shown, named or written to a scene file
     */
    SceneObject *root() const { return m_root.get(); }

    /**
     * @brief Finds the instance that owns an entity
     * @param entity The entity to look up
     * @return The instance, or nullptr if the entity is not authored
     */
    SceneObject *instanceFor(ecs::Entity entity) const;

    /**
     * @brief Finds the scene object holding an id, internal ones included
     * @param id The id to look for
     * @return The scene object, or nullptr if none in this scene holds the id
     */
    SceneObject *findObjectById(InstanceId id) const;

    /**
     * @brief Destroys an instance along with its subtree, or once the frame has been simulated when called while the scene
     *        is simulating or from a script
     * @param instance The instance to destroy, ignored if it is the root
     */
    void destroyInstance(SceneObject *instance);

    /**
     * @brief A slot in none of the tick lists
     */
    static constexpr uint32_t INVALID_TICK_SLOT = UINT32_MAX;

    /**
     * @brief Takes a slot in the list walked during one phase of each update
     * @param instance The instance to start ticking
     * @param phase The phase to tick it in
     * @return The slot the instance was put in
     */
    uint32_t registerTick(Instance *instance, TickPhase phase);

    /**
     * @brief Releases a slot in a phase's tick list
     * @param slot The slot to free
     * @param phase The phase the slot was taken in
     */
    void unregisterTick(uint32_t slot, TickPhase phase);

    /**
     * @brief Writes the scene's settings and its whole instance tree
     * @param node Cursor to write the scene's object into
     */
    void serialize(WriteNode node) const;

    /**
     * @brief Builds a scene from a scene document
     * @param node Cursor to the scene's object
     * @return The new scene, or nullptr if the document could not be read
     */
    static std::unique_ptr<Scene> deserialize(ReadNode node);

    /**
     * @brief Captures this scene's current contents into a document it can be restored from
     * @return The snapshot, which has to outlive the restoreFrom call that reads it
     */
    SerialDocument snapshot() const;

    /**
     * @brief Reverts this scene to a snapshot, keeping every instance the snapshot and the scene share
     * @param node Cursor to the scene's object, which has to outlive the call
     * @return True if the scene now matches the snapshot
     */
    bool restoreFrom(ReadNode node);

    /**
     * @brief Puts an entity's mesh into the TLAS, replacing the instance it already had
     * @param entity The entity to trace against
     */
    void registerBLAS(ecs::Entity entity);

    /**
     * @brief Takes an entity's mesh out of the TLAS
     * @param entity The entity to stop tracing against
     */
    void unregisterBLAS(ecs::Entity entity);

    /**
     * @brief The scene's top level acceleration structure
     * @return The structure, or nullptr if the scene has none
     */
    TLAS *getTLAS() { return m_tlas.get(); }

    /**
     * @brief Gives this scene ray traced global illumination, doing nothing if it already has it
     */
    void enableGlobalIllumination();

    /**
     * @brief The scene's probe based global illumination
     * @return The probes, or nullptr until enableGlobalIllumination has been called
     */
    DynamicDiffuseGI *globalIllumination() const { return m_globalIllumination.get(); }

    /**
     * @brief Brings the traced instance data and the probes up to date, once per frame however many views draw this scene
     * @param frameIndex The frame in flight the probes are updated for
     * @return A counter that reaches zero once this frame's probes are published, or nullptr if the scene has no global
     * illumination
     */
    Counter *updateGlobalIllumination(uint32_t frameIndex);

    /**
     * @brief Get the GPU data mirror
     */
    SceneRenderData *getRenderData() { return m_renderData.get(); }
    const SceneRenderData *getRenderData() const { return m_renderData.get(); }

    /**
     * @brief Starts simulating this scene
     */
    void beginSimulation();

    /**
     * @brief Stops simulating this scene
     */
    void endSimulation();

    /**
     * @brief Sets how long a script may keep the engine waiting before it is stopped, which makes every script slower
     * @param limit The time, empty for no limit, used from the next time simulating begins
     */
    void setScriptTimeLimit(std::optional<std::chrono::duration<double>> limit) { m_scriptTimeLimit = limit; }

    /**
     * @brief What this scene's scripts run in
     * @return The runtime, or nullptr while the scene is not being simulated
     */
    scripting::LuaRuntime *scriptRuntime() const { return m_scriptRuntime.get(); }

  public:
    bool locked = false;
    bool active = false;

    /**
     * @brief Fires when instances are added to or removed from this scene, for views mirroring the tree
     */
    EventSignal<void()> onHierarchyChanged;

  private:
    /**
     * @brief Updates every instance registered in one phase
     * @param phase The phase to run
     * @param dt Seconds since the last update
     */
    void runTickPhase(TickPhase phase, float dt);

    /**
     * @brief Advances the rigid body simulation and writes the result back onto the transforms
     * @param dt Seconds to advance by
     */
    void stepPhysics(float dt);

    /**
     * @brief Re-aims the shadow maps whose light or transform changed since this scene last looked
     */
    void updateShadowViews();

    /**
     * @brief Brings the acceleration structure up to date with the scene
     */
    void updateTLAS();

    /**
     * @brief Hands every body the simulation moved this step back to the node it drives
     */
    void syncSimulatedTransforms();

    /**
     * @brief Destroys every instance under the root, leaving the root itself
     */
    void clearInstances();

    /**
     * @brief Destroys every instance whose destruction was put off
     */
    void destroyPendingInstances();

  private:
    ecs::Registry m_registry{CHANNEL_COUNT};
    Environment *m_environment = nullptr;
    std::unique_ptr<SceneRenderData> m_renderData;
    std::unique_ptr<PhysicsSystem> m_physics;
    std::vector<physics::BodyState> m_simulatedStates;
    Controller *m_activeController = nullptr;
    SceneSettings m_config;

    // this scene's own position in the channels that stale a shadow map's view matrix
    ecs::Bookmark m_shadowTransformBookmark;
    ecs::Bookmark m_shadowLightBookmark;

    std::unique_ptr<TLAS> m_tlas;
    ecs::Bookmark m_tlasTransformBookmark;

    std::unique_ptr<RtInstanceData> m_rtInstanceData;
    std::unique_ptr<DynamicDiffuseGI> m_globalIllumination;
    std::unique_ptr<Counter> m_globalIlluminationJobs;
    std::atomic<uint64_t> m_globalIlluminationUpdatedFrame{UINT64_MAX};

    std::array<FreeList<Instance *>, TICK_COUNT> m_ticking;
    bool m_isSimulating = false;

    struct PendingDestroy {
        SceneObject *instance;
        std::shared_ptr<bool> alive;
    };
    std::vector<PendingDestroy> m_pendingDestroys;

    std::optional<std::chrono::duration<double>> m_scriptTimeLimit;
    std::unique_ptr<scripting::LuaRuntime> m_scriptRuntime;

    // declared last so its subtree tears down before anything destroyEntity touches
    std::unique_ptr<SceneObject> m_root;

    friend class Environment;
};
} // namespace Rapture

#endif // RAPTURE__SCENE_H
