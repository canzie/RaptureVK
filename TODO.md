uncouple the engines core - allow running headless (decoupling of
graphics/window related stuff from the core), is a must for future headless
servers

### ui/editor

    - set up a good way for settings, these need to then be serialised
        - color mapping/palette
        - hsv/hsl preference
        - couple sizings like gaps/borders/corners
        - an actual settings/preferences panel to open
    - make the gizmo support discrete steps, also the gizmo direction maybe be cooked.
    - check all the clears done, and which ones are redundant.

### Terrain

    - Add a path to use custom heightmaps first, for the time being it will take priority over fully procedural worksflows
    - fix the random black triangles
    - get a basic editor panel going for adjusting certain parameters about how it is rendered
    - go over the material, check if terrain materials are a strict superset of regular materials (if yes then we can use reg mats on terrain)
    - create a nicer terrain material, maybe using noise or some actual textures->texture import flow

### Engine Architecture


- make it run on windows???
- TODO later: BC7 (high quality RGBA) and BC6H (HDR) encoders
- shader/pipeline hot reloading
- parallise/jobify shader compilation (note, current stack size is too small for this, maybe spawn another process and use gslang exec???)
- virtual texturing??? like decima i guess

---
- parseanimations from gltf
- animation events
- editor side of this, including a timeline for the animation and a panel to view skeletons? or skeletal meshes maybe? or maybe just a skeleton panel with a mesh preview?
- have a talk about extensions/plugins
- auto save
- editor settings
- project settings
- a way to check if something is dirty, like if a scene objects wasnt saved yet, then show a little circle on the workspace tab
- selection border
- snapping when sizing/using gizmo, snapping when moving items, like corner snapping, or like when free moving a cube make it so it gets placed on floor behind/below it, so it drags over the floor instead of trough?
- forward+ renderer ontop for blended materials
- add support for masked objects in gbuffer pass (like folliage)
- audio.
- check if we can add enums to lua

# features / stuff to add

- animations
- post processing
- some limit testing
- volumetric fog/clouds
- audio
- ui(in game)
- game?
