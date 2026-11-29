#pragma once
#include "Submesh.h"
#include "Vertex.h"
#include <DirectXCollision.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Ландшафт из карт высот: 16 тайлов R16, общая сетка, квадродерево
// с уровнями детализации и отсечением по пирамиде видимости.
class Terrain
{
public:
    struct Node
    {
        DirectX::BoundingBox bounds;
        DirectX::BoundingBox surfaceBounds;
        std::array<int, 4> children = { -1, -1, -1, -1 };
        unsigned int submesh = 0;
        unsigned int level = 0;
        int x = 0;
        int z = 0;
        int cells = 0;
    };

    static void Generate(const std::string& directory);

    void Load(
        const std::string& directory,
        std::vector<Vertex>& vertices,
        std::vector<uint32_t>& indices,
        std::vector<Submesh>& submeshes);

    std::vector<unsigned int> Select(
        const DirectX::BoundingFrustum& frustum,
        const DirectX::XMFLOAT3& eye,
        bool culling,
        bool lod) const;

    const std::vector<Node>& Nodes() const { return mNodes; }
    unsigned int Culled() const { return mCulled; }

private:
    float Height(int x, int z) const;
    int Build(
        std::vector<Vertex>& vertices,
        std::vector<uint32_t>& indices,
        std::vector<Submesh>& submeshes,
        int x,
        int z,
        int cells,
        unsigned int level);

    int mResolution = 0;
    float mSize = 0;
    float mSkirtBottom = 0;
    std::vector<float> mHeights;
    std::vector<Node> mNodes;
    mutable unsigned int mCulled = 0;
    mutable std::vector<bool> mSplit;
};
