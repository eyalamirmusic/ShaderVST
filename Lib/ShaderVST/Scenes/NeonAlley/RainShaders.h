#pragma once

#include <ShaderVST/Render/ShaderHelpers.h>

namespace ShaderVST::NeonAlley
{
using namespace eacp::GPU;

// Where the alley is seen from, and the light of each quarter of its length.
struct AlleyView
{
    void visit(ShaderVisitor& visitor)
    {
        visitor("alleyEye", eye);
        visitor("alleyRight", right);
        visitor("alleyUp", up);
        visitor("alleyForward", forward);
        visitor("alleyLens", lens);
        visitor("alleyLight0", light0);
        visitor("alleyLight1", light1);
        visitor("alleyLight2", light2);
        visitor("alleyLight3", light3);
    }

    Float3 toView(const Float3& place) const
    {
        auto away = place - eye.xyz();
        return float3(
            dot(away, right.xyz()), dot(away, up.xyz()), dot(away, forward.xyz()));
    }

    // Of a point seen by toView().
    Float2 toScreen(const Float3& seen) const
    {
        return seen.xy() * lens.xy() / max(seen.z(), nearest);
    }

    Float3 getLight(const Float& z) const
    {
        constexpr auto firstLight = -2.4f;
        constexpr auto lightSpacing = 4.8f;

        auto place = clamp((firstLight - z) / lightSpacing, 0.f, 3.f);
        auto light = mix(light0.xyz(), light1.xyz(), clamp(place, 0.f, 1.f));
        light = mix(light, light2.xyz(), clamp(place - 1.f, 0.f, 1.f));
        return mix(light, light3.xyz(), clamp(place - 2.f, 0.f, 1.f));
    }

    static constexpr auto nearest = 0.05f;

    Uniform<Float4> eye;
    Uniform<Float4> right;
    Uniform<Float4> up;
    Uniform<Float4> forward;

    // xy: clip space per unit at a distance of one, zw: clip space per pixel.
    Uniform<Float4> lens;

    Uniform<Float4> light0;
    Uniform<Float4> light1;
    Uniform<Float4> light2;
    Uniform<Float4> light3;
};

// One streak an instance, as long as a camera's shutter would show it. They fill a
// box in front of the eye, which slides over them without carrying them along.
struct FallingRain final : ShaderProgram
{
    static constexpr auto reach = 9.f;
    static constexpr auto halfAlleyWidth = 1.65f;
    static constexpr auto ceiling = 6.f;
    static constexpr auto streakLength = 0.2f;
    static constexpr auto dropWidth = 0.0022f;

    FallingRain() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto seed = toFloat(instanceId());
        auto random = float4(getHash(float2(seed, 1.7f)),
                             getHash(float2(seed, 23.1f)),
                             getHash(float2(seed, 57.9f)),
                             getHash(float2(seed, 91.3f)));

        auto facing = select(view.forward.z() < 0.f, -1.f, 1.f);
        auto along = fract(random.z() - view.eye.z() * facing / reach) * reach;
        auto fallen = fract(random.y() + fall * (0.8f + 0.4f * random.w()));
        auto bottom = float3((random.x() * 2.f - 1.f) * halfAlleyWidth,
                             (1.f - fallen) * ceiling,
                             view.eye.z() + facing * along);
        auto top = bottom + float3(constant(0.012f), streakLength, 0.f);

        auto seenBottom = view.toView(bottom);
        auto seenTop = view.toView(top);
        auto from = view.toScreen(seenBottom);
        auto to = view.toScreen(seenTop);

        auto pixels = (to - from) / view.lens.zw();
        auto direction = pixels / max(length(pixels), 0.001f);
        auto sideways = float2(-direction.y(), direction.x()) * view.lens.zw();
        auto width = dropWidth * view.lens.x() / view.lens.z()
                     / max(seenBottom.z(), view.nearest);
        auto drawnWidth = clamp(width, 1.1f, 3.5f);
        auto place = mix(from, to, corner.y() * 0.5f + 0.5f)
                     + sideways * corner.x() * drawnWidth * 0.5f;

        auto isSeen = seenBottom.z() > 0.35f && seenTop.z() > 0.35f;
        setPosition(float4(select(isSeen, place.x(), 4.f), place.y(), 0.f, 1.f));

        auto fade = smoothstep(0.35f, 1.2f, seenBottom.z())
                    * (1.f - smoothstep(reach * 0.6f, reach, seenBottom.z()));
        auto light = varying(view.getLight(bottom.z()) * fade * strength
                                 * min(width / drawnWidth, 1.f),
                             Interpolation::flat());
        auto across = varying(corner);
        auto softness =
            (1.f - across.x() * across.x()) * (1.f - across.y() * across.y());
        setFragment(float4(light * softness, 1.f));
    }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        view.visit(visitor);
        EACP_GPU_FIELDS(visitor, fall, strength)
    }

    AlleyView view;

    // In boxes fallen through.
    Uniform<Float> fall;
    Uniform<Float> strength;
};

// Rings that drops make in the wet ground, one an instance.
struct RainRings final : ShaderProgram
{
    static constexpr auto halfWidth = 1.f;
    static constexpr auto reach = 7.f;

    RainRings() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&ScreenVertex::position);
        auto seed = toFloat(instanceId());
        auto life = age + getHash(float2(seed, 3.3f));
        auto drop = floor(life);
        auto progress = life - drop;

        auto facing = select(view.forward.z() < 0.f, -1.f, 1.f);
        auto acrossAlley = getHash(float2(seed, drop + 11.f)) * 2.f - 1.f;
        auto alongAlley = getHash(float2(seed + 0.5f, drop + 47.f));
        auto along = fract(alongAlley - view.eye.z() * facing / reach) * reach;
        auto size = mix(constant(0.012f), 0.085f, progress);
        auto place = float3(acrossAlley * halfWidth + corner.x() * size,
                            constant(0.004f),
                            view.eye.z() + facing * along + corner.y() * size);
        auto seen = view.toView(place);
        auto screen = view.toScreen(seen);
        auto isSeen = seen.z() > 0.3f;
        setPosition(float4(select(isSeen, screen.x(), 4.f), screen.y(), 0.f, 1.f));

        auto fade = (1.f - progress) * (1.f - progress)
                    * (1.f - smoothstep(reach * 0.5f, reach, along));
        auto light = varying(view.getLight(place.z() - 2.f) * fade * strength,
                             Interpolation::flat());
        auto inside = varying(corner);
        auto radius = length(inside);
        auto ring = exp((radius - 0.78f) * (radius - 0.78f) * -90.f);
        auto farSide = 0.55f + 0.45f * inside.y();
        setFragment(float4(light * ring * farSide, 1.f));
    }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        view.visit(visitor);
        EACP_GPU_FIELDS(visitor, age, strength)
    }

    AlleyView view;

    // In lives of a ring.
    Uniform<Float> age;
    Uniform<Float> strength;
};

} // namespace ShaderVST::NeonAlley
