#include "RecordingText.h"

#include <cstdio>
#include <sstream>

namespace ShaderVST
{
namespace
{
// Of a text that is too wide: how much of its start has room together with this end.
// Whole UTF-8 characters.
std::size_t getFittingLength(const eacp::UI::Component& component,
                             const std::string& text,
                             const std::string& end,
                             float width)
{
    auto font = component.getHostFont();
    auto getWholeLength = [&](std::size_t length)
    {
        while (length > 0
               && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80)
            --length;

        return length;
    };

    auto fits = std::size_t {0};
    auto tooLong = text.size();

    while (tooLong - fits > 1)
    {
        auto middle = (fits + tooLong) / 2;
        auto shortened = text.substr(0, getWholeLength(middle)) + end;
        auto isTooLong = component.measureText(shortened, font) > width;
        (isTooLong ? tooLong : fits) = middle;
    }

    return getWholeLength(fits);
}
} // namespace

std::string getClockText(double seconds)
{
    auto total = static_cast<int>(seconds);
    auto hours = total / 3600;
    auto minutes = total / 60 % 60;
    char buffer[32];

    if (hours > 0)
        std::snprintf(
            buffer, sizeof(buffer), "%d:%02d:%02d", hours, minutes, total % 60);
    else
        std::snprintf(buffer, sizeof(buffer), "%d:%02d", minutes, total % 60);

    return buffer;
}

std::string getSizeText(int width, int height)
{
    return std::to_string(width) + "x" + std::to_string(height);
}

std::string getSettingsText(const MovieFormat& format)
{
    return getSizeText(format.width, format.height) + ", "
           + std::to_string(format.framesPerSecond) + " fps"
           + (format.transparentBackground ? ", transparent" : "");
}

std::vector<std::string> wrapText(const eacp::UI::Component& component,
                                  const std::string& text,
                                  float width)
{
    auto font = component.getHostFont();
    auto result = std::vector<std::string> {};
    auto words = std::istringstream {text};

    for (auto word = std::string {}; words >> word;)
    {
        auto longer = result.empty() ? word : result.back() + " " + word;

        if (result.empty() || component.measureText(longer, font) > width)
            result.push_back(word);
        else
            result.back() = longer;

        while (component.measureText(result.back(), font) > width)
        {
            auto length = getFittingLength(component, result.back(), "", width);

            if (length == 0)
                break;

            auto rest = result.back().substr(length);
            result.back().resize(length);
            result.push_back(rest);
        }
    }

    return result;
}

std::string fitText(const eacp::UI::Component& component,
                    const std::string& text,
                    float width)
{
    if (component.measureText(text, component.getHostFont()) <= width)
        return text;

    auto end = std::string {"..."};
    return text.substr(0, getFittingLength(component, text, end, width)) + end;
}

} // namespace ShaderVST
