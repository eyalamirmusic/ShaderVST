#include "TerrainShaders.h"

#include <eacp/GPU/Codegen/ShaderSets.h>

using namespace ShaderVST;

EACP_SHADER_SET()
{
    visit<Terrain::RecordKernel>(rendererAnalyzerOptions.numBands);
    visit<Terrain::HeightKernel, Terrain::SlopeKernel, Terrain::MoodKernel>();
    visit<Terrain::SkyShader>();

    for (auto withoutSky: {false, true})
    {
        visit<Terrain::GroundShader>(withoutSky);
        visit<Terrain::WaterShader>(withoutSky);
    }
}
