#include <rapture/assets/materials/AMaterial.h>

#include <rapture/messages/MessageLog.h>

namespace Rapture {

AMaterial::AMaterial(std::unique_ptr<BaseMaterial> material) : m_material(std::move(material)) {}

const TypeInfo &AMaterial::staticType()
{
    static const TypeInfo type("AMaterial", &Asset::staticType());
    return type;
}

const TypeInfo &AMaterial::type() const
{
    return staticType();
}

std::vector<uint8_t> AMaterial::serialize() const
{
    return m_material->serialize();
}

bool AMaterial::compileGraph()
{
    for (const GraphDiagnostic &diagnostic : m_material->compileGraph()) {
        if (diagnostic.level == GraphDiagnosticLevel::INFO) {
            continue;
        }

        MessageLocation location{.name = m_material->getName(), .location = AssetLocation{.asset = handle()}};
        if (diagnostic.nodeId != INVALID_GRAPH_NODE_ID) {
            location.location = GraphNodeLocation{.asset = handle(), .nodeId = diagnostic.nodeId};
        }

        if (diagnostic.level == GraphDiagnosticLevel::ERROR) {
            MessageLog::error(diagnostic.message, std::move(location));
        } else {
            MessageLog::warning(diagnostic.message, std::move(location));
        }
    }
    return m_material->isGraphCompiled();
}

void AMaterial::onLoaded()
{
    compileGraph();
}

} // namespace Rapture
