#include "TerrainShaders.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace Terrain;
using eacp::Maths::Mat4;
using eacp::Maths::Vec3;

constexpr std::string_view styles[] = {"Solid", "Wireframe", "Contours"};

constexpr auto style = Control::choice("style", "Style", styles);
constexpr auto height = Control::percent("height", "Height", 1.f, 2.f);
constexpr auto speed =
    Control::slider("speed", "Scroll Speed", 4.f, 70.f, 26.f).withDecimals(0);
constexpr auto sharpness = Control::percent("sharpness", "Ridge Sharpness", 0.5f);
constexpr auto cameraHeight =
    Control::percent("cameraHeight", "Camera Height", 0.35f);
constexpr auto sway = Control::percent("sway", "Camera Sway", 0.4f);
constexpr auto aurora = Control::percent("aurora", "Aurora", 1.f, 2.f);
constexpr auto fog = Control::percent("fog", "Fog", 0.35f);

constexpr Control controls[] = {
    style, height, speed, sharpness, cameraHeight, sway, aurora, fog};

struct Camera
{
    Camera(float raised, float swaying, float phase, float aspect)
    {
        halfHeight = std::clamp(0.384f * std::sqrt(1.3f / aspect), 0.384f, 0.62f);
        halfWidth = halfHeight * aspect;

        auto pitch = std::lerp(0.03f, 0.30f, raised)
                     + std::sin(phase * 0.71f + 2.f) * swaying * 0.012f;
        auto yaw = std::sin(phase * 0.53f) * swaying * 0.10f;
        auto roll = std::sin(phase * 0.61f + 1.f) * swaying * 0.035f;

        eye = {std::sin(phase * 0.53f + 0.9f) * swaying * 0.42f * halfWidth,
               std::lerp(0.5f, 3.6f, raised)
                   + std::sin(phase * 0.83f) * swaying * 0.10f,
               std::lerp(3.3f, 4.4f, raised)};

        forward = {std::sin(yaw) * std::cos(pitch),
                   -std::sin(pitch),
                   -std::cos(yaw) * std::cos(pitch)};
        auto level = Vec3 {std::cos(yaw), 0.f, std::sin(yaw)};
        auto upright = getCross(level, forward);
        right = getSum(level, std::cos(roll), upright, std::sin(roll));
        up = getSum(upright, std::cos(roll), level, -std::sin(roll));

        auto target = Vec3 {eye.x + forward.x, eye.y + forward.y, eye.z + forward.z};
        auto fieldOfView = 2.f * std::atan(halfHeight);
        viewProjection = Mat4::perspective(aspect, fieldOfView, 0.1f, 600.f)
                         * Mat4::lookAt(eye, target, up);
    }

    static Vec3 getCross(const Vec3& a, const Vec3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    static Vec3 getSum(const Vec3& a, float ofA, const Vec3& b, float ofB)
    {
        return {a.x * ofA + b.x * ofB, a.y * ofA + b.y * ofB, a.z * ofA + b.z * ofB};
    }

    static Vec3 getScaled(const Vec3& vector, float scale)
    {
        return {vector.x * scale, vector.y * scale, vector.z * scale};
    }

    Vec3 eye;
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    Mat4 viewProjection;
    float halfWidth = 1.f;
    float halfHeight = 1.f;
};

struct TerrainScene final : Scene
{
    void prepare(Device& deviceToUse,
                 const Analyzer& analyzer,
                 const SceneTarget& targetToUse) override
    {
        device = &deviceToUse;
        target = targetToUse;
        makeBuffers();

        record.emplace(analyzer.getOptions().numBands);
        record->stereoLevels = analyzer.getStereoLevels();
        record->energies = analyzer.getEnergies();
        record->onsets = analyzer.getOnsets();
        record->levels = *levels;
        record->prepare(deviceToUse);

        heights.levels = *levels;
        heights.ground = *ground;
        heights.prepare(deviceToUse);

        slopeKernel.ground = *ground;
        slopeKernel.slopes = *slopes;
        slopeKernel.prepare(deviceToUse);

        moodKernel.energies = analyzer.getEnergies();
        moodKernel.mood = *mood;
        moodKernel.prepare(deviceToUse);

        constexpr auto reflectionTarget = SceneTarget {.sampleCount = 1};
        prepareSky(picture, analyzer, target);
        prepareSky(reflection, analyzer, reflectionTarget);
        makeGround(reflection, analyzer, reflectionTarget, 2, false);
        makeSurfaces(analyzer, false);
    }

    void render(Frame& frame,
                const Texture& texture,
                const SceneFrame& sceneFrame) override
    {
        if (water->withoutSky != sceneFrame.transparentBackground)
            makeSurfaces(sceneFrame.analyzer, sceneFrame.transparentBackground);

        auto& values = sceneFrame.controls;
        phase = std::fmod(phase + sceneFrame.delta, 20000.f);
        auto camera = Camera {values.getFloat(cameraHeight),
                              values.getFloat(sway) * 1.6f,
                              phase,
                              sceneFrame.getAspect()};
        resizeReflection(sceneFrame);

        {
            auto pass = frame.beginCompute("Terrain shape");
            shape(pass, sceneFrame, camera);
        }

        {
            auto pass = frame.beginPass(*mirrored, {.label = "Terrain reflection"});
            drawView(pass, reflection, sceneFrame, camera, true);
        }

        auto emptiness = sceneFrame.transparentBackground ? 0.f : 1.f;
        auto pass = frame.beginPass(
            texture, {.clearColor = {0.f, 0.f, 0.f, emptiness}, .label = "Terrain"});
        drawView(pass, picture, sceneFrame, camera, false);
    }

private:
    struct View
    {
        SkyShader sky;
        std::optional<GroundShader> ground;
    };

    void makeBuffers()
    {
        auto makeSilent = [&](int numValues)
        {
            auto zeros = std::vector<float>(static_cast<std::size_t>(numValues));
            return device->makeBuffer(std::span<const float> {zeros},
                                      BufferUsage::Storage);
        };

        levels.emplace(makeSilent(numPoints));
        ground.emplace(makeSilent(numPoints * 2));
        slopes.emplace(makeSilent(numPoints * 3));
        mood.emplace(makeSilent(Analyzer::numEnergies));
    }

    void prepareSky(View& view,
                    const Analyzer& analyzer,
                    const SceneTarget& viewTarget) const
    {
        view.sky.setVertices(screenQuad);
        bind(view.sky, analyzer);
        view.sky.prepare(viewTarget.getPipeline());
    }

    void makeGround(View& view,
                    const Analyzer& analyzer,
                    const SceneTarget& viewTarget,
                    int stride,
                    bool withoutSky) const
    {
        auto& land = view.ground.emplace(withoutSky);
        makeMesh(land, stride);
        land.ground = *ground;
        land.slopes = *slopes;
        bind(land, analyzer);
        land.prepare(viewTarget.getPipeline(BlendMode::None, true));
    }

    void makeWater(const Analyzer& analyzer, bool withoutSky)
    {
        auto corners = {WaterVertex {-500.f, 5.f},
                        WaterVertex {500.f, 5.f},
                        WaterVertex {-500.f, -500.f},
                        WaterVertex {-500.f, -500.f},
                        WaterVertex {500.f, 5.f},
                        WaterVertex {500.f, -500.f}};
        water.emplace(withoutSky);
        water->setVertices(std::vector<WaterVertex> {corners});
        bind(*water, analyzer);
        water->prepare(target.getPipeline(BlendMode::None, true));
    }

    // The ground and the water of the picture. Those in the reflection keep the sky.
    void makeSurfaces(const Analyzer& analyzer, bool withoutSky)
    {
        makeGround(picture, analyzer, target, 1, withoutSky);
        makeWater(analyzer, withoutSky);
    }

    void bind(Landscape& shader, const Analyzer& analyzer) const
    {
        shader.mood = *mood;
        shader.onsets = analyzer.getOnsets();
    }

    static void makeMesh(GroundShader& shader, int stride)
    {
        auto vertices = std::vector<GridVertex> {};
        auto indices = std::vector<std::uint32_t> {};

        auto addRow = [&](int row)
        {
            for (auto column = 0; column < numColumns; column += stride)
                vertices.push_back(
                    {static_cast<float>(column), static_cast<float>(row)});
        };

        addRow(-1);
        addRow(0);
        for (auto row = 1; row < numRows; row += stride)
            addRow(row);

        auto width = static_cast<std::uint32_t>((numColumns - 1) / stride + 1);
        auto numVertices = static_cast<std::uint32_t>(vertices.size());

        for (auto front = std::uint32_t {0}; front + width < numVertices; ++front)
        {
            if (front % width == width - 1)
                continue;

            auto back = front + width;
            for (auto index: {front, front + 1, back, back, front + 1, back + 1})
                indices.push_back(index);
        }

        shader.setVertices(vertices);
        shader.setIndices(indices.data(), static_cast<int>(indices.size()));
    }

    void resizeReflection(const SceneFrame& frame)
    {
        auto reflectionWidth = std::max(frame.width / 2, 1);
        auto reflectionHeight = std::max(frame.height / 2, 1);

        if (mirrored && mirrored->width() == reflectionWidth
            && mirrored->height() == reflectionHeight)
            return;

        auto descriptor = TextureDescriptor {};
        descriptor.width = reflectionWidth;
        descriptor.height = reflectionHeight;
        descriptor.format = TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        descriptor.depth = true;
        mirrored.emplace(device->makeTexture(descriptor));
    }

    static float getSpread(const Camera& camera) { return camera.halfWidth; }

    void shape(ComputePass& pass, const SceneFrame& frame, const Camera& camera)
    {
        auto& values = frame.controls;
        auto rowsPerSecond = values.getFloat(speed);

        auto before = std::floor(scroll);
        scroll += frame.delta * rowsPerSecond;
        auto numNewRows = static_cast<int>(std::floor(scroll) - before);
        scroll = std::fmod(scroll, static_cast<float>(scrollPeriod));

        auto previousSlot = newestSlot;
        newestSlot = (newestSlot + numNewRows) % numRows;

        moodKernel.rise = getFollow(frame.delta, 14.f);
        moodKernel.fall = getFollow(frame.delta, 3.2f);
        pass.dispatch(moodKernel, Analyzer::numEnergies);

        record->newestSlot = static_cast<std::uint32_t>(newestSlot);
        record->previousSlot = static_cast<std::uint32_t>(previousSlot);
        record->follow =
            getFollow(frame.delta, std::max(rowsPerSecond * 1.5f, 12.f));
        record->numNewRows = static_cast<std::uint32_t>(numNewRows);
        pass.dispatch(*record, numColumns);
        pass.barrier();

        auto progress = scroll - std::floor(scroll);
        heights.newestSlot = static_cast<std::uint32_t>(newestSlot);
        heights.scroll = scroll;
        heights.sharpness = values.getFloat(sharpness);
        heights.tallness =
            std::lerp(0.15f, 1.f, values.getFloat(height)) * getTallness(camera);
        heights.progress = progress;
        heights.spread = getSpread(camera);
        pass.dispatch(heights, numPoints);
        pass.barrier();

        slopeKernel.progress = progress;
        slopeKernel.spread = getSpread(camera);
        pass.dispatch(slopeKernel, numPoints);
        pass.barrier();
    }

    static float getFollow(float seconds, float perSecond)
    {
        return 1.f - std::exp(-seconds * perSecond);
    }

    // Lower where the spectrum is squeezed, or it turns to needles.
    static float getTallness(const Camera& camera)
    {
        return std::clamp(std::pow(camera.halfWidth / 0.68f, 0.4f), 0.6f, 1.15f);
    }

    void drawView(RenderPass& pass,
                  View& view,
                  const SceneFrame& frame,
                  const Camera& camera,
                  bool isMirrored)
    {
        auto& values = frame.controls;
        auto upright = isMirrored ? -1.f : 1.f;
        auto resolution = isMirrored ? 0.5f : 1.f;

        if (isMirrored || !frame.transparentBackground)
            drawSky(pass, view.sky, frame, camera, upright);

        if (!isMirrored)
            drawWater(pass, frame, camera);

        auto& land = *view.ground;
        light(land, frame);
        land.viewProjection =
            camera.viewProjection * Mat4::scale(Vec3 {1.f, upright, 1.f});
        land.eye = Vec3 {camera.eye.x, camera.eye.y * upright, camera.eye.z};
        land.submerged = isMirrored ? 0.f : 1.f;
        land.progress = scroll - std::floor(scroll);
        land.spread = getSpread(camera);
        land.scroll = scroll;
        land.sharpness = values.getFloat(sharpness);
        land.style = values.getFloat(style);
        land.pixelScale = frame.pixelScale * resolution;
        pass.draw(land);
    }

    void drawSky(RenderPass& pass,
                 SkyShader& sky,
                 const SceneFrame& frame,
                 const Camera& camera,
                 float upright)
    {
        light(sky, frame);
        sky.forward = camera.forward;
        sky.right = Camera::getScaled(camera.right, camera.halfWidth);
        sky.up = Camera::getScaled(camera.up, camera.halfHeight);
        sky.upright = upright;
        sky.aurora = frame.controls.getFloat(aurora);
        sky.pixelsPerUnit = static_cast<float>(frame.height) * 0.5f
                            / (camera.halfHeight * frame.pixelScale);
        sky.time = phase;
        pass.draw(sky);
    }

    void drawWater(RenderPass& pass, const SceneFrame& frame, const Camera& camera)
    {
        light(*water, frame);
        water->mirrored = *mirrored;
        water->viewProjection = camera.viewProjection;
        water->eye = camera.eye;
        water->width = static_cast<float>(frame.width);
        water->height = static_cast<float>(frame.height);
        water->scroll = scroll;
        water->time = phase;
        pass.draw(*water);
    }

    static void light(Landscape& shader, const SceneFrame& frame)
    {
        auto amount = frame.controls.getFloat(fog);
        shader.paletteColours = frame.paletteColours;
        shader.thickness = 0.004f + amount * amount * 0.4f;
    }

    Device* device = nullptr;
    SceneTarget target;

    std::optional<Buffer> levels;
    std::optional<Buffer> ground;
    std::optional<Buffer> slopes;
    std::optional<Buffer> mood;
    std::optional<Texture> mirrored;

    std::optional<RecordKernel> record;
    HeightKernel heights;
    SlopeKernel slopeKernel;
    MoodKernel moodKernel;

    View picture;
    View reflection;
    std::optional<WaterShader> water;

    float scroll = 0.f;
    float phase = 0.f;
    int newestSlot = 0;
};
} // namespace

const SceneInfo& getTerrainScene()
{
    static constexpr auto info = SceneInfo {.id = "terrain",
                                            .name = "Terrain",
                                            .category = "3D",
                                            .controls = controls,
                                            .create = makeScene<TerrainScene>,
                                            .transparency = Transparency::Coverage};
    return info;
}

} // namespace ShaderVST
