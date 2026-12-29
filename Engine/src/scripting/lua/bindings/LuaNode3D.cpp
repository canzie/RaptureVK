#include "scripting/lua/bindings/LuaBindings.h"
#include "scripting/lua/bindings/LuaInstanceMembers.h"

#include <rapture/scene/instances/Box3D.h>
#include <rapture/scene/instances/Camera3D.h>
#include <rapture/scene/instances/Capsule3D.h>
#include <rapture/scene/instances/DirectionalLight3D.h>
#include <rapture/scene/instances/Mesh3D.h>
#include <rapture/scene/instances/Plane3D.h>
#include <rapture/scene/instances/PointLight3D.h>
#include <rapture/scene/instances/SkeletalMesh3D.h>
#include <rapture/scene/instances/Sphere3D.h>
#include <rapture/scene/instances/SpotLight3D.h>
#include <rapture/scene/instances/SpringArm3D.h>
#include <rapture/scene/instances/StaticMesh3D.h>

namespace Rapture::scripting {

void registerNode3DBindings(sol::state_view lua)
{
    auto node3D =
        lua.new_usertype<LuaHandle<Node3D>>("Node3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addNode3DMembers(node3D);
    LuaHandleBase::registerType<Node3D>();

    auto camera =
        lua.new_usertype<LuaHandle<Camera3D>>("Camera3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addNode3DMembers(camera);
    LuaHandleBase::registerType<Camera3D>();

    auto mesh = lua.new_usertype<LuaHandle<Mesh3D>>("Mesh3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addMesh3DMembers(mesh);
    LuaHandleBase::registerType<Mesh3D>();

    auto staticMesh = lua.new_usertype<LuaHandle<StaticMesh3D>>("StaticMesh3D", sol::no_constructor, sol::base_classes,
                                                                sol::bases<LuaHandleBase>());
    addMesh3DMembers(staticMesh);
    LuaHandleBase::registerType<StaticMesh3D>();

    auto skeletalMesh = lua.new_usertype<LuaHandle<SkeletalMesh3D>>("SkeletalMesh3D", sol::no_constructor, sol::base_classes,
                                                                    sol::bases<LuaHandleBase>());
    addMesh3DMembers(skeletalMesh);
    LuaHandleBase::registerType<SkeletalMesh3D>();

    auto springArm = lua.new_usertype<LuaHandle<SpringArm3D>>("SpringArm3D", sol::no_constructor, sol::base_classes,
                                                              sol::bases<LuaHandleBase>());
    addNode3DMembers(springArm);
    springArm["length"] = sol::property(
        [](const LuaHandle<SpringArm3D> &self, sol::this_state state) { return resolveHandle(self, state)->length(); },
        [](LuaHandle<SpringArm3D> &self, float length, sol::this_state state) { resolveHandle(self, state)->setLength(length); });
    springArm["followsControlRotation"] =
        sol::property([](const LuaHandle<SpringArm3D> &self,
                         sol::this_state state) { return resolveHandle(self, state)->followsControlRotation(); },
                      [](LuaHandle<SpringArm3D> &self, bool follows, sol::this_state state) {
                          resolveHandle(self, state)->setFollowsControlRotation(follows);
                      });
    LuaHandleBase::registerType<SpringArm3D>();
}

void registerShape3DBindings(sol::state_view lua)
{
    auto box = lua.new_usertype<LuaHandle<Box3D>>("Box3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addMesh3DMembers(box);
    LuaHandleBase::registerType<Box3D>();

    auto sphere =
        lua.new_usertype<LuaHandle<Sphere3D>>("Sphere3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addMesh3DMembers(sphere);
    LuaHandleBase::registerType<Sphere3D>();

    auto plane =
        lua.new_usertype<LuaHandle<Plane3D>>("Plane3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addMesh3DMembers(plane);
    LuaHandleBase::registerType<Plane3D>();

    auto capsule =
        lua.new_usertype<LuaHandle<Capsule3D>>("Capsule3D", sol::no_constructor, sol::base_classes, sol::bases<LuaHandleBase>());
    addMesh3DMembers(capsule);
    LuaHandleBase::registerType<Capsule3D>();
}

void registerLight3DBindings(sol::state_view lua)
{
    auto directionalLight = lua.new_usertype<LuaHandle<DirectionalLight3D>>("DirectionalLight3D", sol::no_constructor,
                                                                            sol::base_classes, sol::bases<LuaHandleBase>());
    addLight3DMembers(directionalLight);
    LuaHandleBase::registerType<DirectionalLight3D>();

    auto pointLight = lua.new_usertype<LuaHandle<PointLight3D>>("PointLight3D", sol::no_constructor, sol::base_classes,
                                                                sol::bases<LuaHandleBase>());
    addRangedLight3DMembers(pointLight);
    LuaHandleBase::registerType<PointLight3D>();

    auto spotLight = lua.new_usertype<LuaHandle<SpotLight3D>>("SpotLight3D", sol::no_constructor, sol::base_classes,
                                                              sol::bases<LuaHandleBase>());
    addRangedLight3DMembers(spotLight);
    LuaHandleBase::registerType<SpotLight3D>();
}

} // namespace Rapture::scripting
