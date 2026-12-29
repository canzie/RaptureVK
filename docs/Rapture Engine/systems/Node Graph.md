# Node Graph

**Related: [[Material Graph Compiler]], [[Terrain System Research]]**

The part of a graph that is the same whatever the graph is for. Lives in `rapture/graph/` and knows nothing about materials.

- **`NodeGraph`** is the authored graph: nodes, connections between their pins, parameters and the output node.
- **`NodeSet`** is the list of node types one kind of graph is built from. Each `NodeDefinition` has a name, category, description, pins, settings and the variants of its operation. A setting is a value authored on the node that nothing can be wired into, like the octaves of a noise. The set also names its own categories.
- **`PinType`** and **`PinValue`** are the values pins carry, shared by every kind of graph.

A node's type is a plain id that only means something within its node set, so two kinds of graph can number their nodes independently. 0 is always no type.

What every kind of graph has to do before it can run is shared too. `NodeGraphIndex` (private, `Engine/src/graph/`) finds nodes and wires, orders the nodes feeding the output, detects loops and checks wires and parameter nodes. Problems are reported as `GraphDiagnostic`, a level, a message and the node at fault. Materials check every node, a [[Terrain Graph]] only the ones leading to its output.

How a node runs is not in here, each kind of graph keeps that next to its own node set. Materials do it in `MaterialNodeRegistry`, which pairs the material node set with the GLSL of every node, and `MaterialGraph` is a `NodeGraph` plus its domain.

## Saving

A graph is saved as it was drawn, before compiling, so unconnected nodes, cycles and a missing output node all survive. `NodeGraph::serialize` writes everything but what a kind adds itself, `MaterialGraph` only puts its domain in front. Node types are stored by `typeName`, so enum values can move.

A graph holds at most `MAX_GRAPH_NODES` (2048) nodes. Loading rejects a larger one, the compiler refuses it and the editor stops adding. Loading also checks every count against the bytes left before allocating for it.

A base material keeps the authored graph apart from the compiled one. `setGraph` replaces the authored graph, `compileGraph` builds from it, and on failure instances keep drawing with what compiled last. A material whose graph does not compile still loads, with `INVALID_GRAPH_ID`, and its instances draw with the default material and hold on to their overrides until it does.

Node positions, pan and zoom are not part of the graph. The editor keeps them in the asset file's [[Tool Data]].

## Editing

The editor is split the same way.

- **`GraphCanvas`** holds boxes and the curves between them, and does panning, zooming, moving and selecting. It knows nothing about nodes, so a graph that does not look like nodes with pins can still use it.
- **`PinGraphEditor`** edits a graph from any `NodeSet` on a `GraphCanvas`: pins, wires, value fields, variants and the add node menu. It gets the node set and a `NodeCategoryVisual` per category. Its owner can add rows of its own to a node and hears when a node's values change.
- The panel for one kind of graph owns a `PinGraphEditor` and adds what only that kind has. `NodeEditorPanel` does this for materials with the base material, its parameters, the output node and the texture previews.
