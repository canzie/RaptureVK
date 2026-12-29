# Scripting Workspace

A code editor over all of a project's scripts, `Editor/src/workspaces/ScriptingWorkspace.h`. The mock is `tools/ui_mock/scripting.html`, how scripts run is in [[Scripting Foundations]].

## Panels

- **Scripts** lists every content folder with only the scripts in it. Folders without any are dimmed and start closed. New Script creates in the selected folder, or beside the selected script. A new script or folder starts out being renamed.
- **The editor** has one tab per open script. Each shows line numbers, a find bar on Ctrl+F and a status line.
- **Output** is the panel described in [[Message Log]].
- **Problems** (`ScriptErrorsPanel`) lists the errors in the scripts. A click opens the script at the line.

## Indentation

What Tab inserts and how far apart the guides are is set by `indentWithTabs` and `indentWidth` in the editor config, four spaces by default. A script is never looked at for it.

## Errors

`ScriptErrorList` holds two kinds. Saving a script checks that it is valid Lua, which is only shown here and never in Output. Errors from running a script are taken from the message log. Nothing is checked while typing. The errors of a script go away when it is saved, all of them when a world is about to be played again (`GameEvents::onWorldPlayStarting`). An error older than the file is not taken over.

## Still open

- Undo and redo, and keeping the indentation on Enter
- A warning when closing a tab with unsaved changes
- A script changed outside the editor is not noticed, and saving overwrites it
- Nothing tells the Scripts panel about files changed elsewhere, so it reads the folders again when it is shown
- Suggestions while typing and a list of what a script declares, both for much later
