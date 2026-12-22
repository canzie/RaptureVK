# Tool Data

**Related: [[Node Graph]]**

Bytes a tool keeps in an asset's file for itself, such as where the nodes of a material graph sit. The engine stores them and checks they are not damaged, and never looks at what is in them.

An asset file is a 64 byte header, the metadata, the payload and then the tool data. The header holds the size and checksum of each part. An asset without tool data has a size of 0 there.

- `AssetManager::saveAsset` takes the bytes as an optional parameter. Leaving it out keeps what the file already has, so saving an asset from somewhere else does not wipe it.
- `AssetManager::readToolData` returns the bytes as they were saved.

Removing the tool data must never change how the asset behaves, so anything that affects the result belongs in the payload. The tool puts its own version in the bytes and falls back to a default when it cannot read them. The material editor stores a `GraphCanvasLayout`.
