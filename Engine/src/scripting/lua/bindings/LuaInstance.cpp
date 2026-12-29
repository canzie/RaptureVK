#include "scripting/lua/LuaStateContext.h"
#include "scripting/lua/bindings/LuaBindings.h"
#include "scripting/lua/bindings/LuaInstanceMembers.h"

#include <rapture/scene/Scene.h>
#include <rapture/scene/instances/Folder.h>

namespace Rapture::scripting {

void registerInstanceBindings(sol::state_view lua)
{
    auto instance =
        lua.new_usertype<LuaHandle<Instance>>("Instance", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addInstanceMembers(instance);
    LuaHandleBase::registerType<Instance>();

    instance["new"] = [](const std::string &className, sol::optional<sol::object> parentValue, sol::this_state state) {
        sol::state_view lua(state);
        if (!InstanceRegistry::containsObject(className)) {
            luaL_error(state, "no scene object class is registered under that name");
        }
        if (!classHasLuaSide(lua, className)) {
            return sol::make_object(lua, sol::lua_nil);
        }

        Scene &scene = LuaStateContext::of(lua).scene();
        SceneObject *parent = scene.root();
        if (parentValue.has_value() && parentValue->valid()) {
            parent = resolveInstanceArgument(*parentValue, state)->as<SceneObject>();
            if (parent == nullptr) {
                luaL_error(state, "a parent has to be a scene object");
            }
        }

        SceneObject *raw = parent->addChild(InstanceRegistry::createObject(className, scene, className));
        if (raw == nullptr) {
            luaL_error(state, "the parent is being destroyed");
        }
        raw->ready();
        return LuaHandleBase::push(lua, raw);
    };

    auto sceneObject = lua.new_usertype<LuaHandle<SceneObject>>("SceneObject", sol::no_constructor, sol::base_classes,
                                                                sol::bases<LuaHandleBase>());
    addSceneObjectMembers(sceneObject);
    LuaHandleBase::registerType<SceneObject>();

    auto folder =
        lua.new_usertype<LuaHandle<Folder>>("Folder", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addSceneObjectMembers(folder);
    LuaHandleBase::registerType<Folder>();
}

} // namespace Rapture::scripting
