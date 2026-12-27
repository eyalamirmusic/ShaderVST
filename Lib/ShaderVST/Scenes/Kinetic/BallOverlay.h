#pragma once

#include "GridMotion.h"
#include "HallCamera.h"

#include <ShaderVST/Render/Palette.h>

#include <MakeASound/MakeASoundCore.h>
#include <eacp/GPU/GPU.h>

#include <array>
#include <optional>

namespace ShaderVST::Kinetic
{

struct OverlaySettings
{
    // Of the spheres' metal, by column.
    std::array<Colour, numColumns> metal;

    // Of the spheres in each other, for a picture that lacks them.
    bool reflectsNeighbours = true;

    // Times the light on the wires.
    float wireLight = 1.f;
    float sunLight = 1.f;

    int height = 1;
};

// Finishes a picture of the hall: colours the spheres' metal, reflects them in each
// other, and draws the wires, whose true width is less than a pixel, by coverage.
class BallOverlay
{
public:
    explicit BallOverlay(eacp::GPU::Device& device);
    ~BallOverlay();

    // Copies the linear picture to the target, which is single-sampled and has a
    // depth buffer, and draws over it.
    void draw(eacp::GPU::Frame& frame,
              const eacp::GPU::Texture& picture,
              const eacp::GPU::Texture& target,
              const BallHeights& heights,
              const CameraPose& camera,
              const OverlaySettings& settings);

private:
    struct Shaders;

    MakeASound::OwningPointer<Shaders> shaders;
};

} // namespace ShaderVST::Kinetic
