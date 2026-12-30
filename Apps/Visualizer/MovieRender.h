#pragma once

#include "PerformancePicture.h"

#include <functional>
#include <memory>

namespace ShaderVST
{

struct MovieOptions
{
    eacp::FilePath performance {};

    // With the format's extension. One that is there is replaced once the movie is
    // complete.
    eacp::FilePath movie {};

    MovieFormat format {};

    // How long it may hold up the message thread at a time. Takes longer for a frame
    // that does, and when a scene starts.
    eacp::Time::MS slice {8};
};

// Renders a performance to a movie on the message thread, in slices between which the
// event loop goes on. Message thread only.
class MovieRender
{
public:
    // Gets an empty string for a complete movie, or else what went wrong, for the user.
    using OnFinished = std::function<void(const std::string& error)>;

    // False without a GPU, or where eacp cannot write movies.
    static bool isSupported();

    // Whether this system can write movies with a transparent background.
    static bool canBeTransparent();

    // Starts at once, but calls onFinished only later, once, from the event loop. It may
    // delete this object.
    MovieRender(const MovieOptions& options, OnFinished onFinished);

    // Cancels.
    ~MovieRender();

    MovieRender(const MovieRender&) = delete;
    MovieRender& operator=(const MovieRender&) = delete;

    // Leaves nothing behind, and onFinished is not called any more.
    void cancel();

    // From the start until onFinished is called or cancel().
    bool isRunning() const;

    // From 0 to 1.
    double getProgress() const;

private:
    struct Native;
    std::shared_ptr<Native> native;
};

} // namespace ShaderVST
