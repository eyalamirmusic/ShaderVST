#include "MovieControls.h"

#include "MovieFile.h"
#include "RecordingText.h"

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/UI/Component/SafePointer.h>

#include <cmath>
#include <utility>

namespace ShaderVST
{
using namespace eacp::UI;
using eacp::Graphics::FileDragOptions;

namespace
{
constexpr auto savedSeconds = 8.0;
constexpr auto dragDistance = 4.f;

constexpr auto gap = 6.f;
constexpr auto exportWidth = 66.f;
constexpr auto cancelWidth = 54.f;
constexpr auto saveWidth = 48.f;
constexpr auto shortestBar = 40.f;
constexpr auto barHeight = 6.f;
constexpr auto narrowestDragArea = 58.f;
constexpr auto roomForLongText = 160.f;
constexpr auto textMargin = 10.f;
constexpr auto gripWidth = 14.f;

void paintGrip(Graphics& g, const Rect& area)
{
    constexpr auto dot = 2.5f;
    constexpr auto step = 5.f;

    for (auto column = 0; column < 2; ++column)
        for (auto row = 0; row < 3; ++row)
            g.fillRoundedRect({area.x + static_cast<float>(column) * step,
                               area.y + area.h * 0.5f
                                   + static_cast<float>(row - 1) * step - dot * 0.5f,
                               dot,
                               dot},
                              dot * 0.5f);
}

// The last callback is on the message thread, and is dropped when the application quits.
void copyInBackground(
    const eacp::FilePath& movie,
    const eacp::FilePath& target,
    std::function<bool(const eacp::FilePath&, const eacp::FilePath&)> copy,
    std::function<void(bool)> onFinished)
{
    auto hasSucceeded = std::make_shared<bool>(false);
    auto task = eacp::Threads::PoolTask {};

    task.work = [movie, target, copy = std::move(copy), hasSucceeded]
    { *hasSucceeded = copy(movie, target); };
    task.onMainThread = [hasSucceeded, onFinished] { onFinished(*hasSucceeded); };
    task.onCancelled = [onFinished] { onFinished(false); };

    if (!eacp::Threads::ThreadPool::shared().submit(std::move(task)))
        onFinished(false);
}
} // namespace

MovieActions::MovieActions()
    : chooseSaveFile(eacp::Apps::chooseSaveFileAsync)
    , startFileDrag(
          [](Component& source, const auto& paths, const FileDragOptions& options)
          { return source.startFileDrag(paths, options); })
    , copy(copyMovie)
    , reveal(eacp::Files::revealInFileManager)
{
}

MovieDragArea::MovieDragArea()
{
    setInterceptsMouseClicks(true);
    setMouseCursor(eacp::Graphics::MouseCursor::PointingHand);
}

void MovieDragArea::paint(Graphics& g)
{
    auto& theme = getHostTheme();
    auto area = getLocalBounds();
    auto corner = theme.get(ThemeKeys::buttonCorner);

    g.setColour(theme.get(isMouseOver() ? ThemeKeys::accentDim : ThemeKeys::panel));
    g.fillRoundedRect(area, corner);
    g.setColour(theme.get(ThemeKeys::accent));
    g.drawRoundedRect(area, corner);

    area.removeFromLeft(textMargin);
    paintGrip(g, area);
    area.removeFromLeft(gripWidth);
    g.setColour(theme.get(ThemeKeys::text));

    for (auto* text: {"Drag the movie from here", "Drag the movie", "Drag"})
        if (measureText(text, getHostFont()) <= area.w)
            return g.drawText(text, area);
}

void MovieDragArea::mouseEnter(const MouseEvent&)
{
    repaint();
}

void MovieDragArea::mouseExit(const MouseEvent&)
{
    repaint();
}

void MovieDragArea::mouseDown(const MouseEvent&)
{
    hasStarted = false;
}

void MovieDragArea::mouseDrag(const MouseEvent& event)
{
    auto distance = std::hypot(event.position.x - event.downPosition.x,
                               event.position.y - event.downPosition.y);

    if (hasStarted || event.button != eacp::Graphics::MouseButton::Left
        || distance < dragDistance)
        return;

    // Last and a copy, as the editor may close before the drag returns.
    hasStarted = true;
    auto start = onDrag;
    start();
}

MovieControls::MovieControls(MovieSession& sessionToUse)
    : session(sessionToUse)
{
    for (auto* child: std::initializer_list<Component*> {
             &exportButton, &cancelButton, &saveButton, &dragArea})
        addChildComponent(*child);

    exportButton.onClick = [this]
    {
        if (hasSettled())
            onExport(recording);
    };
    cancelButton.onClick = [this]
    {
        if (hasSettled() && session.isMaking(recording))
            session.cancel();
    };
    saveButton.onClick = [this]
    {
        if (canShowSaved())
            showSavedFile();
        else if (hasSettled())
            save();
    };
    dragArea.onDrag = [this] { drag(); };
}

bool MovieControls::hasSettled() const
{
    return secondsInState >= settleSeconds;
}

bool MovieControls::isSaving() const
{
    return !savingMovie.path.empty() && savingMovie == movie;
}

bool MovieControls::canShowSaved() const
{
    return !savedMovie.path.empty() && savedMovie == movie;
}

MovieControls::State MovieControls::findState(bool isUsable) const
{
    if (!isUsable)
        return State::Nothing;

    if (session.isMaking(recording))
        return State::Making;

    if (!movie.path.empty())
        return State::Ready;

    return session.isMaking() ? State::Waiting : State::CanMake;
}

std::string MovieControls::findStatus() const
{
    if (state == State::Making)
        return "Making movie, " + std::to_string(percent) + "%";

    if (state == State::Waiting)
        return "Another movie is being made";

    if (state != State::Ready)
        return {};

    if (isSaving())
        return "Saving the movie...";

    return canShowSaved() ? "Movie saved"
                          : "Movie ready, " + getSettingsText(movie.format);
}

bool MovieControls::refresh(double seconds,
                            const eacp::FilePath& newRecording,
                            bool isUsable)
{
    recording = newRecording;
    movie = session.getMovie(recording);
    percent = static_cast<int>(session.getProgress() * 100.0);
    secondsInState += seconds;
    savedShownFor += seconds;

    if (savedShownFor >= savedSeconds)
        savedMovie = {};

    auto newState = findState(isUsable);
    auto hasChanged = newState != state;

    if (hasChanged)
    {
        // What was not there before is in nobody's way.
        secondsInState = state == State::Nothing ? settleSeconds : 0.0;
        state = newState;
    }

    auto newStatus = findStatus();

    if (!hasChanged && newStatus == status)
        return false;

    status = newStatus;
    exportButton.setVisible(state == State::CanMake || state == State::Ready);
    cancelButton.setVisible(state == State::Making);
    saveButton.setVisible(state == State::Ready && !isSaving());
    saveButton.setText(canShowSaved() ? "Show" : "Save");
    dragArea.setVisible(state == State::Ready);
    resized();
    repaint();
    return true;
}

float MovieControls::getNarrowestWidth() const
{
    switch (state)
    {
        case State::CanMake:
            return exportWidth;
        case State::Making:
            return shortestBar + gap + cancelWidth;
        case State::Ready:
            return saveWidth + gap + narrowestDragArea + gap + exportWidth;
        default:
            return 0.f;
    }
}

void MovieControls::resized()
{
    auto area = getLocalBounds();
    auto withBar = area;
    cancelButton.setBounds(withBar.removeFromRight(cancelWidth));

    if (state != State::Ready)
        return exportButton.setBounds(area);

    // In one place, also while it is saved.
    saveButton.setBounds(area.removeFromLeft(saveWidth));
    area.removeFromLeft(gap);
    exportButton.setBounds(area.removeFromRight(exportWidth));
    area.removeFromRight(gap);
    dragArea.setBounds(area);
}

void MovieControls::paint(Graphics& g)
{
    auto& theme = getHostTheme();
    auto area = getLocalBounds();

    if (state == State::Waiting && area.w >= roomForLongText)
    {
        area.removeFromLeft(gap);
        g.setColour(theme.get(ThemeKeys::dimText));
        g.drawText(status, area);
    }

    if (state != State::Making)
        return;

    area.removeFromRight(cancelWidth + gap);
    auto bar =
        Rect {area.x, area.y + (area.h - barHeight) * 0.5f, area.w, barHeight};
    g.setColour(theme.get(ThemeKeys::outline));
    g.fillRoundedRect(bar, barHeight * 0.5f);

    bar.w *= static_cast<float>(percent) / 100.f;
    g.setColour(theme.get(ThemeKeys::accent));

    if (bar.w >= barHeight)
        g.fillRoundedRect(bar, barHeight * 0.5f);
}

void MovieControls::save()
{
    if (isSaving() || !session.checkIsThere(recording))
        return;

    savingMovie = movie;
    session.clearProblem();

    auto options = eacp::Apps::FileSaveOptions {};
    auto extension = std::string {movie.format.getExtension()};
    options.allowedExtensions = {extension.substr(1)};
    options.suggestedName = eacp::Files::legalFileName(recording.stem() + extension);
    options.title = "Save the movie";

    // The controls may be gone by the time either is called. The movie is saved anyway.
    auto onChosen = [controls = SafePointer<MovieControls> {*this},
                     source = movie,
                     copy = actions.copy](const std::optional<std::string>& chosen)
    {
        if (chosen)
        {
            auto target = eacp::FilePath::fromNative(*chosen);
            copyInBackground(source.path,
                             target,
                             copy,
                             [controls, source, target](bool hasSucceeded)
                             {
                                 if (auto* self = controls.get())
                                     self->finishSaving(
                                         source, target, hasSucceeded);
                             });
        }
        else if (auto* self = controls.get(); self && self->savingMovie == source)
            self->savingMovie = {};
    };

    // A copy, as the editor may close before it returns.
    auto choose = actions.chooseSaveFile;
    choose(options, onChosen);
}

void MovieControls::finishSaving(const FinishedMovie& saved,
                                 const eacp::FilePath& target,
                                 bool hasSucceeded)
{
    if (savingMovie == saved)
        savingMovie = {};

    if (!hasSucceeded)
        return session.report("The movie could not be saved there. Try elsewhere.");

    savedMovie = saved;
    savedFile = target;
    savedShownFor = 0.0;
}

void MovieControls::showSavedFile()
{
    if (!actions.reveal(savedFile))
        session.report("The saved movie could not be shown.");
}

void MovieControls::drag()
{
    if (!session.checkIsThere(recording))
        return;

    session.clearProblem();

    // On Windows the drag is over when this returns, and the editor may be gone.
    auto controls = SafePointer<MovieControls> {*this};
    auto start = actions.startFileDrag;

    if (start(*this, {movie.path.str()}, {}))
        return;

    if (auto* self = controls.get())
        self->session.report("The movie could not be dragged. Use Save instead.");
}

} // namespace ShaderVST
