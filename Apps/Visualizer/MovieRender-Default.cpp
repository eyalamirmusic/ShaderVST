#include "MovieRender.h"

#include <eacp/Core/Threads/EventLoop.h>

#include <utility>

namespace ShaderVST
{

struct MovieRender::Native
{
    OnFinished onFinished;
    bool isOver = false;
};

bool MovieRender::isSupported()
{
    return false;
}

bool MovieRender::canBeTransparent()
{
    return false;
}

MovieRender::MovieRender(const MovieOptions&, OnFinished onFinished)
    : native(std::make_shared<Native>(std::move(onFinished)))
{
    eacp::Threads::callAsync(
        [weak = std::weak_ptr {native}]
        {
            auto self = weak.lock();

            if (self && !std::exchange(self->isOver, true))
                self->onFinished("Movies cannot be made on this system.");
        });
}

MovieRender::~MovieRender() = default;

void MovieRender::cancel()
{
    native->isOver = true;
}

bool MovieRender::isRunning() const
{
    return !native->isOver;
}

double MovieRender::getProgress() const
{
    return 0.0;
}

} // namespace ShaderVST
