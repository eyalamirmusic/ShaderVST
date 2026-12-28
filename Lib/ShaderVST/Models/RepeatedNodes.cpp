#include "RepeatedNodes.h"

namespace ShaderVST
{
using namespace EACPModels;

namespace
{
constexpr auto fewestInstances = 16;

bool drawsMeshAlone(const Node& node)
{
    return node.meshIndex >= 0 && node.parent < 0 && node.children.empty()
           && node.skinIndex < 0 && node.weights.empty() && node.instances.empty();
}
} // namespace

Vector<Vector<int>> findRepeatedNodes(const Model& model)
{
    auto nodesOfMesh = Vector<Vector<int>> {};
    nodesOfMesh.resize(model.meshes.size());

    for (auto i = 0; i < model.nodes.size(); ++i)
        if (drawsMeshAlone(model.nodes[i]))
            nodesOfMesh[model.nodes[i].meshIndex].add(i);

    auto repeated = Vector<Vector<int>> {};

    for (const auto& nodes: nodesOfMesh)
        if (nodes.size() >= fewestInstances)
            repeated.add(nodes);

    return repeated;
}

} // namespace ShaderVST
