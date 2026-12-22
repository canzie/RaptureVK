# Node Graph

**Related: [[Material Graph Compiler]], [[Terrain System Research]]**

The part of a graph that is the same whatever the graph is for. Lives in `rapture/graph/` and knows nothing about materials.

- **`NodeGraph`** is the authored graph: nodes, connections between their pins, parameters and the output node.
- **`NodeSet`** is the list of node types one kind of graph is built from. Each `NodeDefinition` has a name, category, description, pins and the variants of its operation. The set also names its own categories.
- **`PinType`** and **`PinValue`** are the values pins carry, shared by every kind of graph.

A node's type is a plain id that only means something within its node set, so two kinds of graph can number their nodes independently. 0 is always no type.

How a node runs is not in here, each kind of graph keeps that next to its own node set. Materials do it in `MaterialNodeRegistry`, which pairs the material node set with the GLSL of every node, and `MaterialGraph` is a `NodeGraph` plus its domain.
