#pragma once

#include "CanDraw.h"

#include <Visualizer/VisualizerPlugin.h>

#include <eacp/Core/Utils/Environment.h>
#include <eacp/UI/UI.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

namespace ShaderVST
{

constexpr auto framesPerSecond = 60;

inline void prepare(VisualizerPlugin& plugin, double sampleRate = 48000.0)
{
    auto spec = MakeASound::ProcessSpec {};
    spec.sampleRate = sampleRate;
    spec.layout = plugin.getBusLayout();
    plugin.prepare(spec);
}

// A chord with a beat, different on the two sides.
struct Music
{
    static constexpr auto sampleRate = 48000.0;
    static constexpr auto samplesPerFrame = 800;
    static constexpr auto twoPi = 6.283185307179586;

    void play(VisualizerPlugin& plugin)
    {
        for (auto n = 0; n < samplesPerFrame; ++n, ++time)
        {
            auto seconds = static_cast<double>(time) / sampleRate;
            auto beat = std::exp(-8.0 * std::fmod(seconds, 0.5));

            for (auto side = 0; side < 2; ++side)
            {
                auto sample = 0.5 * beat * std::sin(twoPi * 55.0 * seconds);

                for (auto partial = 1; partial <= 14; ++partial)
                    sample += 0.16 / partial
                              * std::sin(twoPi * (220.0 + 3.0 * side) * partial
                                         * partial * seconds);

                audio[side][n] = static_cast<float>(sample);
            }
        }

        auto context = MakeASound::ProcessContext {};
        context.prepare(plugin.getBusLayout());
        auto* channels = audio.getChannelPointers();
        context.inputs[0].referTo(channels, 2, samplesPerFrame, 0);
        context.outputs[0].referTo(channels, 2, samplesPerFrame, 0);
        plugin.process(context);
    }

    MakeASound::Buffer audio {2, samplesPerFrame};
    std::int64_t time = 0;
};

// An editor without a window, which draws when it is told to.
struct OpenEditor
{
    OpenEditor(VisualizerPlugin& plugin, float width, float height)
        : editor(plugin.createEditor())
        , host(dynamic_cast<eacp::UI::ComponentHost&>(editor->view()))
    {
        host.setAnimationClockEnabled(false);
        host.setBounds({0.f, 0.f, width, height});

        // Some platforms only tell a view in a window.
        host.resized();
        editor->onAttached();
    }

    ~OpenEditor() { editor->onRemoved(); }

    void drawFrame(double seconds = 1.0 / framesPerSecond)
    {
        host.advanceAnimations(seconds);
        draw();
    }

    void draw() { image = host.renderToImage(1.f); }

    // Draws only the last frame.
    void letPass(double seconds)
    {
        for (auto frame = 1; frame < std::lround(seconds * framesPerSecond); ++frame)
            host.advanceAnimations(1.0 / framesPerSecond);

        drawFrame();
    }

    eacp::UI::Component& getRoot() { return *host.getRootComponent(); }

    template <typename Widget>
    Widget* find(eacp::UI::Component& parent)
    {
        for (auto* child: parent.getChildren())
        {
            if (auto* widget = dynamic_cast<Widget*>(child))
                return widget;

            if (auto* widget = find<Widget>(*child))
                return widget;
        }

        return nullptr;
    }

    eacp::UI::Point getCentre(const eacp::UI::Component& component) const
    {
        return component.localPointToRoot(component.getLocalBounds().center());
    }

    void click(eacp::UI::Point from, eacp::UI::Point to, int clickCount = 1)
    {
        auto event = eacp::Graphics::MouseEvent {};
        event.pos = from;
        event.downPos = from;
        event.clickCount = clickCount;
        host.mouseDown(event);
        event.pos = to;
        host.mouseDragged(event);
        host.mouseUp(event);
    }

    void click(const eacp::UI::Component& component)
    {
        auto centre = getCentre(component);
        click(centre, centre);
    }

    void press(std::uint16_t keyCode)
    {
        auto event = eacp::Graphics::KeyEvent {};
        event.keyCode = keyCode;
        host.keyDown(event);
    }

    float getBrightest(float topShare = 1.f) const
    {
        auto brightest = 0.f;
        auto height =
            static_cast<int>(static_cast<float>(image.height()) * topShare);

        for (auto y = 0; y < height; ++y)
            for (auto x = 0; x < image.width(); ++x)
            {
                auto pixel = image.at(x, y);
                brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
            }

        return brightest;
    }

    // With SHADERVST_EDITOR_PICTURES set to a folder, for a look at the editor.
    void save(const std::string& name) const
    {
        if (auto folder = eacp::getEnv("SHADERVST_EDITOR_PICTURES"))
            image.save((std::filesystem::path {*folder} / (name + ".png")).string());
    }

    MakeASound::OwningPointer<MakeASound::Editor> editor;
    eacp::UI::ComponentHost& host;
    eacp::Graphics::Image image;
};

} // namespace ShaderVST
