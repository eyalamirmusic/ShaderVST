#pragma once

#include "BallOverlay.h"

#include <array>

namespace ShaderVST::Kinetic
{

struct HallLight
{
    bool operator==(const HallLight&) const = default;

    // Times the stored strengths.
    float sun = 1.f;
    float wash = 1.f;
    float skylight = 1.f;

    // Of the strips along the left, far and right walls.
    std::array<EACPModels::Vec3, 3> washColours;
};

// Kinetic.glb with its spheres, lights and cameras by what they do.
class KineticHall
{
public:
    // Drops the wires, which the overlay draws, and adds what the hall needs before
    // the model becomes a stage. Any thread.
    static void adapt(EACPModels::Model& model);

    KineticHall(EACPModels::Model adapted,
                StageLook look,
                eacp::GPU::Device& device);

    // The next step of loading, with no frame open. False once nothing is left to
    // do: call nothing else before.
    bool advance();

    bool isValid() const;
    void setQuality(StageQuality quality);
    void setLight(const HallLight& light);

    // The next picture reflects the hall as it is lit then, without the spheres.
    void refreshReflections();

    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& target,
                const BallHeights& heights,
                OverlaySettings settings);

    HallCamera camera;

private:
    void resizePicture(int width, int height);
    void moveBalls(const BallHeights& heights);
    void hideBalls();
    void applyLight(const HallLight& light);

    eacp::GPU::Device& device;
    ModelStage stage;
    BallOverlay overlay;

    // ModelStage needs a target without a depth buffer.
    std::optional<eacp::GPU::Texture> picture;

    std::array<StageNode, numBalls> balls;
    std::array<StageMaterial, 3> washStrips;
    StageMaterial skylight;
    StageLight sun;
    StageLight areaSkylight;
    std::array<StageLight, 3> areaWashes;
    std::array<StageLight, 2> washSpots;

    HallLight light;
    StageQuality quality = StageQuality::Low;
    bool reflectionsAreOld = false;
};

} // namespace ShaderVST::Kinetic
