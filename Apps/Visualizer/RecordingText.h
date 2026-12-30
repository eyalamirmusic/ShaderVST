#pragma once

#include "MovieFormat.h"

#include <eacp/UI/UI.h>

#include <string>
#include <vector>

namespace ShaderVST
{

// "0:07", "12:34" or "1:02:03".
std::string getClockText(double seconds);

// "1920x1080".
std::string getSizeText(int width, int height);

// "1920x1080, 60 fps" or "1920x1080, 60 fps, transparent".
std::string getSettingsText(const MovieFormat& format);

// The text in lines no wider than this, in the component's font. Breaks a word, such as
// a path, that is wider by itself.
std::vector<std::string> wrapText(const eacp::UI::Component& component,
                                  const std::string& text,
                                  float width);

// As much of the text's start as is no wider than this, in the component's font.
std::string fitText(const eacp::UI::Component& component,
                    const std::string& text,
                    float width);

} // namespace ShaderVST
