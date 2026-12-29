#include "scripting/lua/bindings/LuaBindings.h"
#include "scripting/lua/bindings/LuaInstanceMembers.h"
#include <rapture/scene/instances/RigidBody3D.h>

namespace Rapture::scripting {

static LuaEventSignal s_makeUpdateSignal(ScriptComponent *script)
{
    return LuaEventSignal(
        script, [script, connector = makeLuaEventConnector(script->onUpdateEvent)](
                    LuaScriptRunManager &runs, LuaScriptRun &run, const sol::main_protected_function &callback, bool once) {
            script->setTickEnabled(true);
            return connector(runs, run, callback, once);
        });
}

void registerSceneComponentBindings(sol::state_view lua)
{
    auto sceneComponent = lua.new_usertype<LuaHandle<SceneComponent>>("SceneComponent", sol::no_constructor, sol::base_classes,
                                                                      sol::bases<LuaHandleBase>());
    addSceneComponentMembers(sceneComponent);
    LuaHandleBase::registerType<SceneComponent>();

    auto scriptComponent = lua.new_usertype<LuaHandle<ScriptComponent>>("ScriptComponent", sol::no_constructor, sol::base_classes,
                                                                        sol::bases<LuaHandleBase>());
    addSceneComponentMembers(scriptComponent);
    scriptComponent["onUpdate"] = sol::property([](const LuaHandle<ScriptComponent> &self, sol::this_state state) {
        return s_makeUpdateSignal(resolveHandle(self, state));
    });
    LuaHandleBase::registerType<ScriptComponent>();

    auto characterBody = lua.new_usertype<LuaHandle<CharacterBody3D>>("CharacterBody3D", sol::no_constructor, sol::base_classes,
                                                                      sol::bases<LuaHandleBase>());
    addCharacterBody3DMembers(characterBody);
    LuaHandleBase::registerType<CharacterBody3D>();

    auto rigidBody = lua.new_usertype<LuaHandle<RigidBody3D>>("RigidBody3D", sol::no_constructor, sol::base_classes,
                                                              sol::bases<LuaHandleBase>());
    addPhysicsBody3DMembers(rigidBody);
    LuaHandleBase::registerType<RigidBody3D>();
}

} // namespace Rapture::scripting
