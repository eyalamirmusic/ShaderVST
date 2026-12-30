#include "RecordingsList.h"

#include "Backdrop.h"
#include "RecordingText.h"

#include <eacp/Core/Threads/ThreadPool.h>
#include <eacp/UI/Component/SafePointer.h>

#include <algorithm>
#include <exception>
#include <unordered_map>
#include <utility>

namespace ShaderVST
{
using namespace eacp::UI;

namespace
{
constexpr auto secondsBetweenReads = 2.0;
constexpr auto messageSeconds = 6.0;

constexpr auto widestList = 560.f;
constexpr auto padding = 12.f;
constexpr auto headerHeight = 26.f;
constexpr auto gap = 8.f;
constexpr auto titleWidth = 80.f;
constexpr auto closeWidth = 52.f;
constexpr auto lineHeight = 17.f;

// Of the padding on the right.
constexpr auto scrollbarRoom = padding - 4.f;
constexpr auto emptyHeight = 2.f * RecordingRow::height;
} // namespace

RecordingsList::RecordingsList(PerformanceSession& sessionToUse,
                               MovieSession& moviesToUse)
    : session(sessionToUse)
    , movies(moviesToUse)
{
    setInterceptsMouseClicks(true);
    addChildren({closeButton, scroll});
    scroll.setContent(content);
    closeButton.onClick = [this] { onClose(); };
    setVisible(false);
}

RecordingsList::~RecordingsList() = default;

void RecordingsList::open()
{
    setVisible(true);
    readAgain();
}

void RecordingsList::close()
{
    for (auto& row: rows)
        row->setMode(RecordingRow::Mode::Shown);

    showMessage({});
    setVisible(false);
}

// Anything may be gone by the time the folder was read.
void RecordingsList::read()
{
    isReading = true;
    isOutdated = false;
    sinceRead = 0.0;

    struct Found
    {
        std::vector<ListedPerformance> entries;
        MovieSession::MoviesByPath movies;
    };

    auto found = std::make_shared<Found>();
    auto list = SafePointer<RecordingsList> {*this};
    auto task = eacp::Threads::PoolTask {};

    task.work =
        [folder = session.getFolder(), movieFolder = movies.getFolder(), found]
    {
        found->entries = listPerformances(folder);
        found->movies = MovieSession::findMoviesOf(found->entries, movieFolder);
    };

    task.onMainThread = [list, found, revision = movies.getRevision()]
    {
        if (auto* self = list.get())
        {
            self->isReading = false;

            if (self->isOutdated)
                return;

            self->movies.setFound(std::move(found->movies), revision);
            self->show(found->entries);
        }
    };

    task.onCancelled = [list]
    {
        if (auto* self = list.get())
            self->isReading = false;
    };

    if (!eacp::Threads::ThreadPool::shared().submit(std::move(task)))
        isReading = false;
}

void RecordingsList::readAgain()
{
    isOutdated = true;
}

void RecordingsList::show(const std::vector<ListedPerformance>& entries)
{
    hasReadOnce = true;

    auto old = std::unordered_map<std::string, std::unique_ptr<RecordingRow>> {};

    for (auto& row: rows)
    {
        auto path = row->getEntry().info.path.str();
        old[path] = std::move(row);
    }

    rows.clear();

    for (auto& entry: entries)
    {
        auto known = old.find(entry.info.path.str());

        if (known != old.end())
        {
            known->second->show(entry);
            rows.push_back(std::move(known->second));
            old.erase(known);
        }
        else
            rows.push_back(makeRow(entry));
    }

    placeRows();
    repaint();
}

std::unique_ptr<RecordingRow> RecordingsList::makeRow(const ListedPerformance& entry)
{
    auto row = std::make_unique<RecordingRow>(entry, movies);
    row->onRename = [this, row = row.get()](const std::string& newName)
    { renameRow(*row, newName); };
    row->onDelete = [this, row = row.get()] { deleteRow(*row); };
    row->getMovieControls().onExport = [this](const eacp::FilePath& recording)
    { onExport(recording); };
    content.addChildComponent(*row);
    return row;
}

void RecordingsList::renameRow(RecordingRow& row, const std::string& newName)
{
    auto entry = row.getEntry();

    try
    {
        auto oldPath = entry.info.path;
        entry.info.path = movies.renameRecording(oldPath, newName);

        // The card would name a file that is gone.
        if (session.getSaved() && session.getSaved()->path == oldPath)
            session.dismissSaved();

        showMessage({});
        row.show(entry);
        row.setMode(RecordingRow::Mode::Shown);
    }
    catch (const std::exception& error)
    {
        showMessage(error.what());
    }

    readAgain();
}

void RecordingsList::deleteRow(RecordingRow& row)
{
    auto& path = row.getEntry().info.path;

    if (movies.deleteRecording(path))
    {
        if (session.getSaved() && session.getSaved()->path == path)
            session.dismissSaved();

        deleted.push_back(path);
        showMessage({});
    }
    else
    {
        row.setMode(RecordingRow::Mode::Shown);
        showMessage("The recording could not be deleted. It may be in use.");
    }

    readAgain();
}

void RecordingsList::removeDeletedRows()
{
    if (deleted.empty())
        return;

    std::erase_if(rows,
                  [this](auto& row)
                  {
                      auto& path = row->getEntry().info.path;
                      return std::ranges::find(deleted, path) != deleted.end();
                  });
    deleted.clear();
    placeRows();
    repaint();
}

void RecordingsList::showMessage(const std::string& newMessage)
{
    message = newMessage;
    messageShownFor = 0.0;
}

const std::string& RecordingsList::getMessage() const
{
    return message.empty() ? session.getProblem() : message;
}

void RecordingsList::placeMessage(float width)
{
    if (getMessage() == shownMessage && width == getWidth())
        return;

    shownMessage = getMessage();
    messageLines = wrapText(*this, shownMessage, width - 2.f * padding);

    auto room = width - 2.f * padding - titleWidth - closeWidth - gap;

    if (measureText(shownMessage, getHostFont()) <= room)
        messageLines.clear();

    repaint();
}

float RecordingsList::getMessageHeight() const
{
    return static_cast<float>(messageLines.size()) * lineHeight;
}

void RecordingsList::refresh(double seconds, const Rect& area)
{
    if (!isOpen())
        return;

    sinceRead += seconds;
    messageShownFor += seconds;

    if (!message.empty() && messageShownFor >= messageSeconds)
        showMessage({});

    if (session.isRecording() != wasRecording)
    {
        wasRecording = !wasRecording;
        readAgain();
    }

    if (movies.getRevision() != moviesRevision)
    {
        moviesRevision = movies.getRevision();
        readAgain();
    }

    if (!isReading && (isOutdated || sinceRead >= secondsBetweenReads))
        read();

    removeDeletedRows();

    auto width = getWidthFor(area.w);
    placeMessage(width);
    setBounds(
        {area.x + (area.w - width) * 0.5f, area.y, width, getHeightFor(area.h)});

    // The height may be the same with a message as without.
    resized();
    showRowsInView(seconds);
}

float RecordingsList::getWidthFor(float areaWidth)
{
    return std::min(areaWidth, widestList);
}

float RecordingsList::getHeightFor(float areaHeight) const
{
    auto rowsHeight = std::max(content.getHeight(), emptyHeight);
    return std::min(areaHeight,
                    2.f * padding + headerHeight + getMessageHeight() + gap
                        + rowsHeight);
}

void RecordingsList::placeRows()
{
    auto width = scroll.getWidth();
    auto y = 0.f;

    for (auto& row: rows)
    {
        auto height = row->getWantedHeight();
        row->setBounds({0.f, y, width - scrollbarRoom, height});
        y += height;
    }

    // Also keeps within what there still is to scroll.
    content.setBounds({0.f, 0.f, width, y});
    scroll.resized();
}

// A long list costs no more to draw than a short one.
void RecordingsList::showRowsInView(double seconds)
{
    auto top = scroll.getScrollPosition();
    auto bottom = top + scroll.getHeight();

    for (auto& row: rows)
    {
        auto area = row->getBounds();
        auto isInView = area.y < bottom && area.y + area.h > top;
        row->setVisible(isInView || row->getMode() == RecordingRow::Mode::Renaming);

        if (row->isVisible())
            row->refresh(seconds);
    }

    auto isAsPlaced = [](auto& row)
    { return row->getHeight() == row->getWantedHeight(); };

    if (!std::ranges::all_of(rows, isAsPlaced))
        placeRows();
}

void RecordingsList::resized()
{
    auto area = getLocalBounds().inset(padding);
    auto header = area.removeFromTop(headerHeight);
    closeButton.setBounds(header.removeFromRight(closeWidth));
    area.removeFromTop(getMessageHeight() + gap);

    area.w += scrollbarRoom;
    auto old = scroll.getBounds();

    if (old.y == area.y && old.w == area.w && old.h == area.h)
        return;

    scroll.setBounds(area);
    placeRows();
}

void RecordingsList::paint(Graphics& g)
{
    paintBackdrop(g, *this);

    auto& theme = getHostTheme();
    auto area = getLocalBounds().inset(padding);
    auto header = area.removeFromTop(headerHeight);
    header.removeFromRight(closeWidth + gap);
    g.setColour(theme.get(ThemeKeys::text));
    g.drawText("Recordings", header.removeFromLeft(titleWidth));

    g.setColour(theme.get(ThemeKeys::accent));

    if (messageLines.empty())
        g.drawText(shownMessage, header, Justification::Right);

    for (auto& line: messageLines)
        g.drawText(line, area.removeFromTop(lineHeight));

    if (!rows.empty())
        return;

    area.removeFromTop(gap);
    g.setColour(theme.get(ThemeKeys::dimText));
    g.drawText(hasReadOnce ? "Nothing here yet. Press Record to make a recording."
                           : "Looking for recordings...",
               area,
               Justification::Centred);
}

} // namespace ShaderVST
