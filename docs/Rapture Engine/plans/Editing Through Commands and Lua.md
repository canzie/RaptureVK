# Editing Through Commands and Lua

A plan for driving the whole editor as text, so a script can be written, imported, put on an object, played and checked without the mouse. It is used from the command line at the bottom of the editor and over the command socket, see [[Editor Commands]].

The split is that **commands drive the editor** and **Lua edits the scene**. A game script must never import files or press play, so those are commands. Everything about objects is Lua, because it is already bound for games, see [[Scripting Foundations]], and a loop beats a hundred commands.

Nothing below is built yet unless it says so.

## The workflow it has to carry

1. Write `content/scripts/door.lua` as a normal file.
2. `asset import content/scripts/door.lua`
3. `lua` that makes an object and gives it the script.
4. `play start`, `messages --errors`, `screenshot window`, `play stop`
5. Change the file, play again. Play reads changed scripts by itself.
6. `world save`

## Commands

| Command | What it does | What it stands on |
|---|---|---|
| `workspace`, `panel`, `screenshot` | exist today | `EditorCommands.cpp` |
| `asset import <file> [--to folder] [--name x]` | imports a file, answers with its handle | `AssetManager::importAsset(AssetImportFileRequest)` |
| `asset list [--type t]` | handles, names and types | `AssetManager::getHandlesOfType` |
| `play start`, `play stop` | plays the world in front | `WorldEditorWorkspace::startPlay`, `stopPlay` |
| `messages [--errors] [--since n]` | what Output shows, with file and line | `MessageLog::messagesSince` |
| `world save` | saves the world in front and the project | `WorldEditorWorkspace::saveWorld` |
| `lua <code>`, `lua --file <path>` | runs Lua on the scene in front, answers with what it logged | new |

Import options stay few. Only textures have any a caller would set, `--format` and `--srgb` from `TextureImportConfig`. An option that does not fit the type of file is an error.

A new Lua file is imported on purpose. Nothing imports it by itself.

## The context Lua edits in

Roblox runs its command bar in the same scene the editor shows, in a context apart from the game's scripts. This does the same.

- **A state of its own**, one per open scene, made when the first `lua` call needs it and gone when the scene closes. The state a game plays in is made when play starts and thrown away when it stops, so nothing leaks either way.
- **The same bindings** as a game script. What a game can set, an edit can set.
- **`scene` instead of `script`.** There is no object running the code, so there is no `script`. `scene.root` is where to start.
- **Globals stay between calls**, which is what makes it a REPL. A `local` ends with its call, as in the normal Lua prompt.
- **No time passes**, so `wait`, `delay` and connecting to a signal are errors that say so.
- **Scripts do not run.** A script component put on an object outside play only stores which script it has. `ScriptComponent::onReady` does nothing without a runtime.
- **Not while playing**, at first. Stopping puts the scene back, so an edit would be lost. Looking into a running game is useful later, as a call that says it wants the game.
- **The time limit applies**, an endless loop in an edit freezes the editor the same way.

## What Lua is missing

- `scene.root`, and finding an object by path from it.
- Attaching a script. `addComponent("ScriptComponent")` is refused on purpose, a game script cannot attach a script. The edit context allows it, with `component.script` taking the handle.
- Assets by handle, written `asset://7234981234` everywhere, in what the commands answer, in what they take and in Lua. The prefix says what the number is, and text that does not start with it is an error.
- `mesh` and `material` on meshes.
- A way to list what an object is and has, so the answer to a `lua` call can describe the scene.

## Undo

Everything one `lua` call changes is one undo step. Panels record what they change through `EditedScene`, the Lua bindings change objects directly, so nothing is recorded today.

Two ways to get there, not decided:

- Take the scene down before and after the call, with `Scene::snapshot` that play already uses. Simple and catches everything, costs time and memory for a large scene. `Scene::restoreFrom` has a known use after free that has to be fixed first.
- Have the bindings tell the edit context which object they are about to change. Cheap, but every binding has to do it, and one that forgets breaks undo without a sign.

The first looks better, a big scene is the thing to measure.

## Materials

The engine has what Unreal has. A base material is a graph with named parameters, and a `MaterialInstance` overrides them by name with `setParameter`. Unreal scripts make a dynamic material instance and set its parameters by name. Roblox has a fixed list of materials and a color on every part, which is easy but holds nothing the engine did not think of.

So the shape is an instance by its handle and parameters by name:

```lua
crate.material = "asset://7234981234"
crate.material:set("roughness", 0.4)
```

`set` changes the instance, so everything drawn with it changes, the same as editing it in the material editor. An object that should look different gets another instance. The engine's own default instance is read only.

**For now** objects keep the default material. Creating materials from text is not needed yet. A material made in the editor can be assigned by handle once `material` is bound.

## Order

1. `asset import`, `asset list`, `play`, `messages`, `world save`. A script can then be written, imported and checked, on an object that was set up by hand.
2. `lua` with its own state and `scene`, attaching a script, one undo step per call.
3. `mesh` and `material` by handle.
4. A test village of about thirty capsules, built only through this. What is awkward there decides what comes next.
5. Material parameters.

## Still open

- Which way undo works.
- Whether `lua` should reach a running game, and how a call says so.
- Creating and opening worlds from commands. Left out until something needs it.

Related: [[Scripting Foundations]], [[Lua Scripting]], [[Editor Commands]]
