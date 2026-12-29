# Scripting Foundations

What Lua needs before a whole game's logic can live in it. The engine part comes first, the scripting workspace right after. [[Lua Scripting]] stays the reference for what each class offers a script, this is about how scripts run.

Game logic is Lua. Work that turns out too slow gets a C++ function scripts can call, as long as it is generic, pathfinding for example.

**Related: [[Lua Scripting]], [[Scripting and Extension]], [[Engine Hardening]], [[Editor Visual Sweep]], [[Editor Commands]], [[Scene Component]]**

## What it looks like

Two files. The village is plain data in a module, one script steps it and moves a capsule per villager.

```lua
-- content/scripts/village.lua
local village = { people = {} }

function village.add(name, position)
    table.insert(village.people, { name = name, position = position, target = position })
end

function village.step(dt)
    for _, person in ipairs(village.people) do
        person.position = person.position + (person.target - person.position) * dt
    end
end

return village
```

```lua
-- content/scripts/VillageView.lua, on a Folder in the world
local village = require("scripts/village")

local bodies = {}
for _, person in ipairs(village.people) do
    bodies[person] = Instance.new("Capsule3D", script.owner)
end

script.onUpdate:connect(function(dt)
    village.step(dt)
    for person, body in pairs(bodies) do
        body.position = person.position
    end
end)

spawn(function()
    while true do
        wait(60)
        log("villagers", #village.people)
    end
end)
```

People are table entries, not scene objects with a script each. An object exists only for what has to be seen. That is the advised way to handle many agents, the engine does not enforce it.

## What stands in the way today

| Today | Where |
|---|---|
| An error names the object, not the file | `chunkName` in `LuaRuntime::runScript` |

## The engine part

### A script's run

An object has one script. Code that several objects need goes in a module.

Everything one script component has going belongs together: its environment, its connections, its waiting functions and its update signal. Call that its **run**. It starts when the body runs and ends when the component is detached, its owner is destroyed or play stops. Ending it drops all four, so nothing of a removed script fires again.

The runtime knows which script it is currently calling into, and whatever is connected or started during that call belongs to that script. A shared module's function therefore works for whoever called it. A script that ends its own run finishes the call it is in first.

### Update

`script.onUpdate` is a signal with `dt`, like the one a controller has. A script only ticks while something is connected to it, so a door that waits for an event costs nothing per frame.

It fires in the input phase. `CharacterBody3D` ticks in the pre physics phase, so a `move` from a script reaches physics in the same frame.

### Waiting

- `wait(seconds)` pauses the function it is called in and returns how long it really took.
- `spawn(fn)` starts a function right away and returns once it is done or waits.
- `delay(seconds, fn)` starts one later.

Waiting works everywhere, in a script's body and in a signal's callback too. A callback runs for every time its signal fires, also while earlier calls still wait, because only the script knows which calls matter. So a wait in an update has a call waiting for every frame, and something that repeats every few seconds is better off as a loop with a `wait` in it.

The exceptions are a module while it loads, a function given to `table.sort`, `string.gsub` and the like, and one inside the script's own `coroutine.create` or `coroutine.wrap`. Waiting there is an error that says so.

Every call runs in a coroutine, and one that is done without waiting is used again for the next call.

Time is play time, so pausing pauses every wait. Waits are resumed once per frame, before the input phase, the one that was done first going first. An error in a script's body ends its run, also after a wait. An error anywhere else ends only the function it is in.

### Destroying

`object:destroy()` goes through `Scene::destroyInstance`, which waits for `Scene::simulate` to finish when called during it or from a script, because scripts also call it from physics and possession signals. The object stays usable until then, afterwards using it is an error.

### Classes with no Lua side

An object that does not exist is nil, as it is now. An object that exists but whose class has no Lua side is also nil, with a warning naming the class, once per class per play. The two are told apart in `LuaHandleBase::push`, which gets a null pointer for the first and an unregistered type for the second.

`Instance.new` checks before it creates. A class with no Lua side gives the warning and makes nothing. A name that is no class at all stays an error.

`Box3D`, `Sphere3D`, `Plane3D` and the lights get a Lua side as part of this. `Capsule3D` is new beside the other shapes.

### Shared code

`require("scripts/village")` takes a path below `content` without the extension. The file runs once per play and everyone gets the same returned table. Two files requiring each other is an error naming both, one that returns nothing or failed to load is an error too. A module has globals of its own and no `script`, since it belongs to no object, and it cannot wait while it loads. The functions in it can.

Engine modules such as `require("scene")` and `require("time")` in [[Lua Scripting]] follow when something needs them.

A `.lua` file made outside the editor is not known until it is imported. Nothing imports it by itself.

### Scripts are fixed while playing

Play uses the scripts as they were when it started, modules included. A file changed during play has no effect until the next play. That includes a script or module first used halfway through, so every script in the project is read when play starts and nothing is read from disk after that.

### Errors and endless loops

An error holds the script, the line, the object running it, the message and the call stack. It goes to the [[Message Log]], where one that repeats, such as an error in an update, is a single message with a count.

A call into Lua that runs longer than 10 seconds is stopped with an error at the line it was on, and the script does not run again until the next play. The time counts from the call the engine made, so scripts set off by other scripts share it. A single built-in function that takes forever, such as a bad `string.find` pattern, is not stopped.

The check makes Lua take a slower path for every instruction. Measured on 2026-12-29 with an optimized Lua 5.4.8, calculations took 1.2 to 2.4 times as long and string formatting 1.1 times. So a scene has no limit unless one is set. The editor sets it when play starts, which Editor Settings can turn off, and a game running without the editor never pays for it.

## The workspace part

The mock is `tools/ui_mock/scripting.html`, described in [[Editor Visual Sweep]]. Everything below except points 1, 4 and 6 is written, see [[Scripting Workspace]]. Suggested order, most useful first:

1. **Outside edits.** An open tab without unsaved edits reloads by itself and keeps its cursor. One with unsaved edits shows that the file changed and offers Reload or Keep mine. Today saving overwrites the outside version without a word.
2. **Errors.** Output and Problems tabs, the error pinned to its line, a click goes there.
3. **Scripts panel**, the tree of every script in the project.
4. **Run by**, the objects running the open script.
5. **Highlighting and find.**
6. **Completion and symbols**, much later. Completion needs a list of what is bound, which nothing provides yet.

Points 1 and 2 matter whichever editor the Lua is written in. The rest matters only for writing it inside the engine.

## Order

Steps 1 and 2 are built and tested, `Engine/test/gpu/lua_script_run_test.cpp`.

1. A script's run, `script.onUpdate`. A script whose body fails ends its run, so nothing it connected before the error stays.
2. `destroy`, the warning for classes with no Lua side, the shapes and lights, `Capsule3D`
3. Errors with file and line, the endless loop limit
4. `wait`, `spawn`, `delay`
5. `require`, reading every script when play starts
6. The workspace, in the order above

Each step brings its own tests. The ones that matter most are a removed script whose signals keep firing, a script destroying its own owner, a loop hitting the limit, a file changed during play having no effect until the next one, and thousands of objects made and destroyed from Lua.

Building note for step 4. A callback kept in C++ has to be a `sol::main_protected_function`. The plain kind remembers the coroutine it was made in, which may be gone by the time it is called.

## Still open

- **Values set per object in the editor**, such as a walk speed on one door. Wanted, but it is a design of its own.
- **Saving the state of a running game.** Lua tables are not part of a scene, so nothing writes them today.
- **Lua on more than one thread.** One state per world on the main thread for now. A heavy simulation would then share the frame with everything else, so it has to spread its work or hand it to C++.
- **Whether 10 seconds is the right limit.**
